//! `AppMessage` → 推给 JS 的事件 JSON，纯映射，无 IO。

use iot_app::AppMessage;
use serde_json::{json, Value};

/// 与 TS 侧 `IotEvent` 一一对应：
/// `response` / `failed` / `event` / `connection(disconnected)`。
pub fn app_message_to_json(message: AppMessage) -> Value {
    match message {
        AppMessage::Response {
            request_id,
            response,
        } => {
            let value = serde_json::to_value(&response).unwrap_or(Value::Null);
            let (ok, result) = if let Some(result) = value.get("ok") {
                (true, result.clone())
            } else if let Some(result) = value.get("err") {
                (false, result.clone())
            } else {
                (false, Value::Null)
            };
            json!({ "type": "response", "requestId": request_id, "ok": ok, "result": result })
        }
        AppMessage::Failed {
            request_id,
            reason,
        } => json!({ "type": "failed", "requestId": request_id, "reason": reason.to_string() }),
        AppMessage::Event { method, params } => {
            json!({ "type": "event", "method": method.as_str(), "params": params })
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use iot_proto_core::{Method, ProtoError, Response, ResponseResult};

    #[test]
    fn maps_ok_response() {
        let msg = AppMessage::Response {
            request_id: 7,
            response: Response::ok(7, json!({ "accepted": "get_status" })),
        };
        let v = app_message_to_json(msg);
        assert_eq!(v["type"], "response");
        assert_eq!(v["requestId"], 7);
        assert_eq!(v["ok"], true);
        assert_eq!(v["result"]["accepted"], "get_status");
    }

    #[test]
    fn maps_err_response() {
        let err = ProtoError::new(iot_proto_core::ErrorKind::BadParams, "bad file_url".to_string());
        let msg = AppMessage::Response {
            request_id: 8,
            response: Response {
                request_id: 8,
                result: ResponseResult::Err(err),
            },
        };
        let v = app_message_to_json(msg);
        assert_eq!(v["ok"], false);
        assert!(v["result"]["message"].is_string());
    }

    #[test]
    fn maps_failed_and_event() {
        let failed = app_message_to_json(AppMessage::Failed {
            request_id: 9,
            reason: iot_common::SdkError::new(
                iot_common::SdkErrorKind::Closed,
                "session closed".to_string(),
            ),
        });
        assert_eq!(failed["type"], "failed");
        assert_eq!(failed["requestId"], 9);

        let event = app_message_to_json(AppMessage::Event {
            method: Method::parse("device.job.started").unwrap(),
            params: json!({}),
        });
        assert_eq!(event["type"], "event");
        assert_eq!(event["method"], "device.job.started");
    }
}
