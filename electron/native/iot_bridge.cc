#include "native.hpp"

namespace cavo {
static std::string take(Runtime& r,iot_app_bytes value) {
  std::string output(reinterpret_cast<char*>(value.data),value.len);
  r.iot.symbol<decltype(&iot_app_free_bytes)>("iot_app_free_bytes")(value); return output;
}
static void check(Runtime& r,iot_app_error& error) {
  auto message=take(r,error.message);
  if (error.code!=IOT_APP_STATUS_OK) throw std::runtime_error("iot:"+std::to_string(error.code)+":"+message);
}
napi_value iotCall(Call& c) {
  auto& r=c.runtime; const auto& m=c.method; iot_app_error error{};
  if (m=="create") {
    auto app=r.iot.symbol<decltype(&iot_app_new)>("iot_app_new")(c.request.c_str(),&error);
    check(r,error); if (!app) throw std::runtime_error("IoT app creation returned no handle");
    auto id=++r.sequence; r.apps[id]=app; return result(c.env,id);
  }
  auto app=get(r.apps,c.handle);
  if (m=="connect") {
    uint64_t handle{};
    auto ok=r.iot.symbol<decltype(&iot_app_connect)>("iot_app_connect")(app,c.request.c_str(),&handle,&error);
    check(r,error); if (!ok) throw std::runtime_error("IoT connection was not accepted"); return result(c.env,handle);
  }
  if (m=="send") {
    // The host passes the logical handle and method separately. No JSON parser
    // or domain-specific protocol implementation is introduced in this bridge.
    auto separator=c.extra.find('\n');
    if (separator==std::string::npos) throw std::runtime_error("Expected logical handle and method");
    auto handle=std::stoull(c.extra.substr(0,separator)); auto method=c.extra.substr(separator+1); uint64_t request{};
    auto ok=r.iot.symbol<decltype(&iot_app_send)>("iot_app_send")(app,handle,method.c_str(),
      reinterpret_cast<const uint8_t*>(c.request.data()),c.request.size(),&request,&error);
    check(r,error); if (!ok) throw std::runtime_error("IoT request was not accepted"); return result(c.env,request);
  }
  if (m=="recv" || m=="close") {
    auto handle=std::stoull(c.extra); iot_app_bytes bytes{};
    bool ok=m=="recv" ? r.iot.symbol<decltype(&iot_app_recv)>("iot_app_recv")(app,handle,&bytes,&error)
      : r.iot.symbol<decltype(&iot_app_close)>("iot_app_close")(app,handle,&bytes,&error);
    auto json=take(r,bytes); check(r,error);
    if (!ok && m=="close") throw std::runtime_error("IoT close failed");
    return result(c.env,handle,json);
  }
  if (m=="release") {
    r.iot.symbol<decltype(&iot_app_free)>("iot_app_free")(app); r.apps.erase(c.handle); return result(c.env);
  }
  throw std::runtime_error("Unknown IoT operation");
}
}
