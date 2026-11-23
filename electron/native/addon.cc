#include "native.hpp"
#include <memory>

namespace cavo {
static std::string string(napi_env env, napi_value value) {
  size_t size = 0;
  if (napi_get_value_string_utf8(env, value, nullptr, 0, &size) != napi_ok)
    throw std::runtime_error("Expected a string");
  std::string output(size + 1, '\0');
  napi_get_value_string_utf8(env, value, output.data(), output.size(), &size);
  output.resize(size);
  return output;
}
Runtime::Runtime(const std::string& m, const std::string& c, const std::string& i)
  : maker(m), core(c), iot(i) {
  auto version = maker.symbol<decltype(&maker_abi_version)>("maker_abi_version")();
  if (version >> 16 != MAKER_ABI_VERSION_MAJOR) throw std::runtime_error("Incompatible maker-sdk ABI");
  auto config = std::string("{\"schemaVersion\":1}");
  if (maker.symbol<decltype(&maker_sdk_create)>("maker_sdk_create")(bytes(config), &sdk) != MAKER_STATUS_OK)
    throw std::runtime_error("Cannot create maker-sdk");
}
Runtime::~Runtime() {
  // Normal shutdown drains tasks/runs explicitly. Never destroy a busy handle.
  for (auto [id, reader] : readers) maker.symbol<decltype(&maker_reader_release)>("maker_reader_release")(reader);
  for (auto [id, task] : tasks) maker.symbol<decltype(&maker_task_cancel)>("maker_task_cancel")(task);
  for (auto [id, run] : runs) core.symbol<decltype(&mako_cancel)>("mako_cancel")(run);
  for (auto [id, app] : apps) iot.symbol<decltype(&iot_app_free)>("iot_app_free")(app);
  if (tasks.empty()) {
    for (auto [id, project] : projects) maker.symbol<decltype(&maker_project_release)>("maker_project_release")(project);
    maker.symbol<decltype(&maker_sdk_release)>("maker_sdk_release")(sdk);
  }
  // The process owns pending native workers. Keep their libraries mapped until
  // process teardown rather than dlclose code still in use by those workers.
  if (!tasks.empty()) maker.handle = nullptr;
  if (!runs.empty()) core.handle = nullptr;
  else for (auto [id, engine] : engines) core.symbol<decltype(&mako_engine_destroy)>("mako_engine_destroy")(engine);
}
static napi_value create(napi_env env, napi_callback_info info) {
  try {
    size_t count = 3; napi_value args[3];
    napi_get_cb_info(env, info, &count, args, nullptr, nullptr);
    if (count != 3) throw std::runtime_error("Three explicit native library paths are required");
    auto runtime = std::make_unique<Runtime>(string(env,args[0]), string(env,args[1]), string(env,args[2]));
    napi_value value;
    napi_create_external(env, runtime.get(), [](napi_env, void* data, void*) { delete static_cast<Runtime*>(data); }, nullptr, &value);
    // A runtime owns asynchronous native resources. Ordinary JS GC must not
    // unload their code. This reference is released only with the Node env.
    napi_create_reference(env,value,1,&runtime->lifetime);
    runtime.release();
    return value;
  } catch (const std::exception& error) { napi_throw_error(env, "native_unavailable", error.what()); return nullptr; }
}
static napi_value call(napi_env env, napi_callback_info info) {
  try {
    size_t count = 7; napi_value args[7];
    napi_get_cb_info(env, info, &count, args, nullptr, nullptr);
    if (count < 5) throw std::runtime_error("Incomplete native call");
    void* pointer{}; napi_get_value_external(env, args[0], &pointer);
    if (!pointer) throw std::runtime_error("Missing native runtime");
    auto& runtime = *static_cast<Runtime*>(pointer);
    if (runtime.owner != std::this_thread::get_id()) throw std::runtime_error("Native runtime accessed from a foreign thread");
    double handle = 0; napi_get_value_double(env, args[3], &handle);
    Call input{env, runtime, string(env,args[2]), static_cast<uint64_t>(handle), string(env,args[4])};
    if (count > 5) {
      bool buffer = false; napi_is_buffer(env,args[5],&buffer);
      if (buffer) napi_get_buffer_info(env,args[5],reinterpret_cast<void**>(&input.data),&input.size);
    }
    if (count > 6) input.extra = string(env,args[6]);
    auto domain = string(env,args[1]);
    if (domain == "maker") return makerCall(input);
    if (domain == "core") return coreCall(input);
    if (domain == "iot") return iotCall(input);
    throw std::runtime_error("Unknown native domain");
  } catch (const std::exception& error) { napi_throw_error(env, "native_call_failed", error.what()); return nullptr; }
}
static napi_value init(napi_env env, napi_value exports) {
  napi_property_descriptor properties[] = {
    {"create", nullptr, create, nullptr, nullptr, nullptr, napi_default, nullptr},
    {"call", nullptr, call, nullptr, nullptr, nullptr, napi_default, nullptr}
  };
  napi_define_properties(env, exports, 2, properties);
  return exports;
}
}
NAPI_MODULE(NODE_GYP_MODULE_NAME, cavo::init)
