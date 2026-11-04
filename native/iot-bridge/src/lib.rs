//! napi-rs 门面：Electron 主进程加载本 .node，构造 `IotBridge` 后 connect/send/disconnect/subscribe。

#[macro_use]
extern crate napi_derive;

mod client;
mod config;
mod events;

use client::{ConnectOpts, ConnectTask, DisconnectTask, IotBridge, SendTask};
use napi::bindgen_prelude::*;
use napi::threadsafe_function::ThreadsafeFunction;

#[napi(js_name = "IotBridge")]
pub struct IotBridgeBinding {
    inner: client::IotBridge,
}

#[napi]
impl IotBridgeBinding {
    #[napi(constructor)]
    pub fn new() -> Self {
        Self {
            inner: IotBridge::new(),
        }
    }

    /// 注册 JS 回调并启动 worker 线程。回调收 JSON 字符串（TS 侧 `IotEvent`）。
    #[napi]
    pub fn subscribe(&self, callback: ThreadsafeFunction<String>) {
        self.inner.subscribe(callback);
    }

    #[napi]
    pub fn connect(&self, opts: ConnectOpts) -> AsyncTask<ConnectTask> {
        self.inner.connect(opts)
    }

    #[napi]
    pub fn send(&self, method: String, params: String) -> AsyncTask<SendTask> {
        self.inner.send(method, params)
    }

    #[napi]
    pub fn disconnect(&self) -> AsyncTask<DisconnectTask> {
        self.inner.disconnect()
    }
}
