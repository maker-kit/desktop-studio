//! Broker URL → `MqttConfig`，纯函数，无 IO。mqtt/mqtts 二选一，host:port 必填。

use iot_common::topic::app_principal;
use iot_common::MqttConfig;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Broker {
    pub host: String,
    pub port: u16,
    pub tls: bool,
}

/// 解析 `mqtt://host:port` 或 `mqtts://host:port`。
pub fn parse_broker_url(url: &str) -> Result<Broker, String> {
    let (tls, rest) = if let Some(rest) = url.strip_prefix("mqtts://") {
        (true, rest)
    } else if let Some(rest) = url.strip_prefix("mqtt://") {
        (false, rest)
    } else {
        return Err(format!("unsupported broker scheme: {url}"));
    };
    let (host, port) = rest
        .rsplit_once(':')
        .ok_or_else(|| format!("broker url must include a port: {url}"))?;
    let port: u16 = port
        .parse()
        .map_err(|_| format!("invalid broker port: {url}"))?;
    if host.is_empty() {
        return Err(format!("broker url host is empty: {url}"));
    }
    Ok(Broker {
        host: host.to_string(),
        port,
        tls,
    })
}

/// 组装 app 角色的 MQTT 配置；username 用冻结的 `app:{id}` principal。
pub fn build_config(url: &str, app_id: &str, password: &str) -> Result<MqttConfig, String> {
    let broker = parse_broker_url(url)?;
    Ok(MqttConfig::app(app_id.to_string(), broker.host, broker.port)
        .with_credentials(app_principal(app_id), password.to_string())
        .with_tls(broker.tls))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_plain_mqtt() {
        let b = parse_broker_url("mqtt://127.0.0.1:1883").unwrap();
        assert_eq!(
            b,
            Broker {
                host: "127.0.0.1".into(),
                port: 1883,
                tls: false,
            }
        );
    }

    #[test]
    fn parses_tls_mqtt() {
        let b = parse_broker_url("mqtts://broker.example:8883").unwrap();
        assert_eq!(b.tls, true);
        assert_eq!(b.port, 8883);
    }

    #[test]
    fn rejects_bad_scheme_and_missing_port() {
        assert!(parse_broker_url("http://x:1").is_err());
        assert!(parse_broker_url("mqtt://127.0.0.1").is_err());
        assert!(parse_broker_url("mqtt://127.0.0.1:notaport").is_err());
    }
}
