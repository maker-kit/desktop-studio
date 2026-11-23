#pragma once
#include <node_api.h>
#include <maker_sdk.h>
#include <mako_core.h>
#include <iot_app.h>
#include <dlfcn.h>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace cavo {
struct Library {
  void* handle{};
  explicit Library(const std::string& path) {
    handle = dlopen(path.c_str(), RTLD_LOCAL | RTLD_NOW);
    if (!handle) throw std::runtime_error(dlerror());
  }
  ~Library() { if (handle) dlclose(handle); }
  template<class T> T symbol(const char* name) const {
    auto value = dlsym(handle, name);
    if (!value) throw std::runtime_error(std::string("Missing native symbol: ") + name);
    return reinterpret_cast<T>(value);
  }
};
struct Runtime {
  Library maker, core, iot;
  maker_sdk* sdk{};
  uint64_t sequence = 0;
  std::thread::id owner = std::this_thread::get_id();
  napi_ref lifetime{};
  std::map<uint64_t, maker_project*> projects;
  std::map<uint64_t, maker_task*> tasks;
  std::map<uint64_t, maker_reader*> readers;
  std::map<uint64_t, MakoEngine*> engines;
  std::map<uint64_t, MakoRun*> runs;
  std::map<uint64_t, uint64_t> runOwners;
  std::map<uint64_t, iot_app*> apps;
  Runtime(const std::string&, const std::string&, const std::string&);
  ~Runtime();
};
struct Call {
  napi_env env;
  Runtime& runtime;
  std::string method;
  uint64_t handle;
  std::string request;
  uint8_t* data{};
  size_t size{};
  std::string extra;
};
inline maker_bytes bytes(const std::string& value) {
  return {reinterpret_cast<const uint8_t*>(value.data()), value.size()};
}
inline napi_value object(napi_env env) { napi_value value; napi_create_object(env, &value); return value; }
inline void set(napi_env env, napi_value value, const char* key, napi_value child) {
  napi_set_named_property(env, value, key, child);
}
inline napi_value number(napi_env env, double number) { napi_value value; napi_create_double(env, number, &value); return value; }
inline napi_value text(napi_env env, const std::string& text) {
  napi_value value; napi_create_string_utf8(env, text.data(), text.size(), &value); return value;
}
inline napi_value result(napi_env env, uint64_t handle = 0, const std::string& json = "") {
  auto value = object(env);
  set(env, value, "handle", number(env, static_cast<double>(handle)));
  if (!json.empty()) set(env, value, "json", text(env, json));
  return value;
}
template<class T> T get(const std::map<uint64_t,T>& map, uint64_t id) {
  auto it = map.find(id);
  if (it == map.end()) throw std::runtime_error("Invalid or released native handle");
  return it->second;
}
napi_value makerCall(Call&);
napi_value coreCall(Call&);
napi_value iotCall(Call&);
}
