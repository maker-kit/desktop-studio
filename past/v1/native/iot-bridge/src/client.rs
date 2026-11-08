//! `IotBridge` 的连接态与工作线程。
//!
//! `AppSdk` 持有 `Box<dyn Transport>`（`Transport` 非 `Send`），因此不能跨线程。本模块把它
//! 收敛到一个**单一 worker 线程**：napi 的 connect/send/disconnect 只通过 mpsc 发命令、
//! 在 libuv 线程上等回复；worker 线程独占 `AppSdk`，空闲时轮询 `recv` 并经
//! ThreadsafeFunction（NonBlocking）把事件推回 JS。JS 线程上没有任何同步 FFI。

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::Duration;

use iot_app::{AppSdk, DeviceHandle};
use iot_common::MqttTransport;
use iot_proto_core::Addr;
use napi::bindgen_prelude::*;
use napi::threadsafe_function::{ThreadsafeFunction, ThreadsafeFunctionCallMode};
use napi::Task;
use serde_json::Value;

use crate::config::build_config;
use crate::events::app_message_to_json;

#[napi(object)]
#[derive(Clone)]
pub struct ConnectOpts {
    pub broker_url: String,
    pub app_id: String,
    pub device_id: String,
    pub password: String,
}

type SharedResult<T> = std::result::Result<T, String>;

enum Command {
    Connect {
        opts: ConnectOpts,
        reply: Sender<SharedResult<()>>,
    },
    Send {
        method: String,
        params: String,
        reply: Sender<SharedResult<u32>>,
    },
    Disconnect {
        reply: Sender<SharedResult<()>>,
    },
}

pub struct IotBridge {
    tx: Sender<Command>,
    rx: Mutex<Option<Receiver<Command>>>,
    stop: Arc<AtomicBool>,
}

impl IotBridge {
    pub fn new() -> Self {
        let (tx, rx) = channel();
        Self {
            tx,
            rx: Mutex::new(Some(rx)),
            stop: Arc::new(AtomicBool::new(false)),
        }
    }

    pub fn subscribe(&self, callback: ThreadsafeFunction<String>) {
        let rx = self.rx.lock().ok().and_then(|mut guard| guard.take());
        if let Some(rx) = rx {
            let stop = self.stop.clone();
            thread::spawn(move || worker(rx, stop, callback));
        }
    }

    pub fn connect(&self, opts: ConnectOpts) -> AsyncTask<ConnectTask> {
        AsyncTask::new(ConnectTask::new(self.tx.clone(), opts))
    }

    pub fn send(&self, method: String, params: String) -> AsyncTask<SendTask> {
        AsyncTask::new(SendTask::new(self.tx.clone(), method, params))
    }

    pub fn disconnect(&self) -> AsyncTask<DisconnectTask> {
        AsyncTask::new(DisconnectTask::new(self.tx.clone()))
    }
}

impl Drop for IotBridge {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
    }
}

fn worker(rx: Receiver<Command>, stop: Arc<AtomicBool>, tsfn: ThreadsafeFunction<String>) {
    let mut app: Option<AppSdk> = None;
    let mut handle: Option<DeviceHandle> = None;

    loop {
        if stop.load(Ordering::Relaxed) {
            break;
        }
        match rx.recv_timeout(Duration::from_millis(10)) {
            Ok(Command::Connect { opts, reply }) => {
                let result = connect_inner(&opts, &mut app, &mut handle);
                let _ = reply.send(result);
            }
            Ok(Command::Send {
                method,
                params,
                reply,
            }) => {
                let result = send_inner(&method, &params, &mut app, handle);
                let _ = reply.send(result);
            }
            Ok(Command::Disconnect { reply }) => {
                if let (Some(mut app), Some(handle)) = (app.take(), handle.take()) {
                    let _ = app.close(handle);
                }
                let _ = reply.send(Ok(()));
            }
            Err(RecvTimeoutError::Timeout) => {
                poll_recv(&mut app, &mut handle, &tsfn);
            }
            Err(RecvTimeoutError::Disconnected) => break,
        }
    }

    if let (Some(mut app), Some(handle)) = (app.take(), handle.take()) {
        let _ = app.close(handle);
    }
}

fn connect_inner(
    opts: &ConnectOpts,
    app: &mut Option<AppSdk>,
    handle: &mut Option<DeviceHandle>,
) -> SharedResult<()> {
    if let (Some(mut old), Some(old_handle)) = (app.take(), handle.take()) {
        let _ = old.close(old_handle);
    }
    let config = build_config(&opts.broker_url, &opts.app_id, &opts.password)?;
    let mut new_app = AppSdk::new(Addr::new("client", opts.app_id.clone()));
    let new_handle = new_app
        .connect(
            Addr::new("device", opts.device_id.clone()),
            Box::new(MqttTransport::new(config)),
        )
        .map_err(|e| e.to_string())?;
    *app = Some(new_app);
    *handle = Some(new_handle);
    Ok(())
}

fn send_inner(
    method: &str,
    params: &str,
    app: &mut Option<AppSdk>,
    handle: Option<DeviceHandle>,
) -> SharedResult<u32> {
    let app = app
        .as_mut()
        .ok_or_else(|| "iot bridge is not connected".to_string())?;
    let handle = handle.ok_or_else(|| "iot bridge is not connected".to_string())?;
    let params: Value =
        serde_json::from_str(params).map_err(|e| format!("invalid params JSON: {e}"))?;
    app.send(handle, method, params)
        .map(|request_id| request_id as u32)
        .map_err(|e| e.to_string())
}

fn poll_recv(
    app: &mut Option<AppSdk>,
    handle: &mut Option<DeviceHandle>,
    tsfn: &ThreadsafeFunction<String>,
) {
    let outcome = match (app.as_mut(), *handle) {
        (Some(app), Some(handle)) => match app.recv(handle) {
            Ok(Some(message)) => Some((app_message_to_json(message), false)),
            Ok(None) => None,
            Err(error) => Some((
                serde_json::json!({
                    "type": "connection",
                    "state": "disconnected",
                    "error": error.to_string(),
                }),
                true,
            )),
        },
        _ => None,
    };
    if let Some((event, disconnected)) = outcome {
        if disconnected {
            *app = None;
            *handle = None;
        }
        let _ = tsfn.call(Ok(event.to_string()), ThreadsafeFunctionCallMode::NonBlocking);
    }
}

pub struct ConnectTask {
    tx: Sender<Command>,
    opts: ConnectOpts,
}

impl ConnectTask {
    fn new(tx: Sender<Command>, opts: ConnectOpts) -> Self {
        Self { tx, opts }
    }
}

#[napi]
impl Task for ConnectTask {
    type Output = ();
    type JsValue = ();

    fn compute(&mut self) -> napi::Result<()> {
        let (reply_tx, reply_rx) = channel();
        self.tx
            .send(Command::Connect {
                opts: self.opts.clone(),
                reply: reply_tx,
            })
            .map_err(|e| Error::from_reason(e.to_string()))?;
        reply_rx
            .recv()
            .map_err(|e| Error::from_reason(e.to_string()))?
            .map_err(Error::from_reason)
    }

    fn resolve(&mut self, _env: Env, _output: ()) -> napi::Result<()> {
        Ok(())
    }
}

pub struct SendTask {
    tx: Sender<Command>,
    method: String,
    params: String,
}

impl SendTask {
    fn new(tx: Sender<Command>, method: String, params: String) -> Self {
        Self { tx, method, params }
    }
}

#[napi]
impl Task for SendTask {
    type Output = u32;
    type JsValue = u32;

    fn compute(&mut self) -> napi::Result<u32> {
        let (reply_tx, reply_rx) = channel();
        self.tx
            .send(Command::Send {
                method: self.method.clone(),
                params: self.params.clone(),
                reply: reply_tx,
            })
            .map_err(|e| Error::from_reason(e.to_string()))?;
        reply_rx
            .recv()
            .map_err(|e| Error::from_reason(e.to_string()))?
            .map_err(Error::from_reason)
    }

    fn resolve(&mut self, _env: Env, output: u32) -> napi::Result<u32> {
        Ok(output)
    }
}

pub struct DisconnectTask {
    tx: Sender<Command>,
}

impl DisconnectTask {
    fn new(tx: Sender<Command>) -> Self {
        Self { tx }
    }
}

#[napi]
impl Task for DisconnectTask {
    type Output = ();
    type JsValue = ();

    fn compute(&mut self) -> napi::Result<()> {
        let (reply_tx, reply_rx) = channel();
        self.tx
            .send(Command::Disconnect { reply: reply_tx })
            .map_err(|e| Error::from_reason(e.to_string()))?;
        reply_rx
            .recv()
            .map_err(|e| Error::from_reason(e.to_string()))?
            .map_err(Error::from_reason)
    }

    fn resolve(&mut self, _env: Env, _output: ()) -> napi::Result<()> {
        Ok(())
    }
}
