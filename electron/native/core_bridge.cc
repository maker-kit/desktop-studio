#include "native.hpp"

namespace cavo {
static void check(Runtime& r, int32_t code) {
  if (code >= 0) return;
  auto error = r.core.symbol<decltype(&mako_last_error)>("mako_last_error");
  size_t size=0; error(nullptr,0,&size); std::vector<uint8_t> data(size+1);
  error(data.data(),data.size(),&size);
  throw std::runtime_error("core:"+std::to_string(code)+":"+std::string(reinterpret_cast<char*>(data.data()),size));
}
napi_value coreCall(Call& c) {
  auto& r=c.runtime; const auto& m=c.method;
  if (m=="create" || m=="load") {
    MakoEngine* engine{};
    auto status=m=="create" ? r.core.symbol<decltype(&mako_engine_create_with_api_key)>("mako_engine_create_with_api_key")(
      reinterpret_cast<const uint8_t*>(c.request.data()),c.request.size(),c.data,c.size,&engine)
      : r.core.symbol<decltype(&mako_load_with_api_key)>("mako_load_with_api_key")(
        reinterpret_cast<const uint8_t*>(c.request.data()),c.request.size(),reinterpret_cast<const uint8_t*>(c.extra.data()),
        c.extra.size(),c.data,c.size,&engine);
    check(r,status); auto id=++r.sequence; r.engines[id]=engine; return result(c.env,id);
  }
  if (m=="registerTools") {
    check(r,r.core.symbol<decltype(&mako_register_host_tools)>("mako_register_host_tools")(get(r.engines,c.handle),
      reinterpret_cast<const uint8_t*>(c.request.data()),c.request.size())); return result(c.env,c.handle);
  }
  if (m=="submit" || m=="continue" || m=="resume") {
    auto engine=get(r.engines,c.handle); MakoRun* run{}; int32_t status;
    if (m=="resume") status=r.core.symbol<decltype(&mako_resume)>("mako_resume")(engine,&run);
    else {
      using Fn=decltype(&mako_submit_input_with_options);
      status=r.core.symbol<Fn>(m=="submit" ? "mako_submit_input_with_options" : "mako_continue_task_input_with_options")(
        engine,reinterpret_cast<const uint8_t*>(c.extra.data()),c.extra.size(),c.data,c.size,
        reinterpret_cast<const uint8_t*>(c.request.data()),c.request.size(),&run);
    }
    check(r,status); auto id=++r.sequence; r.runs[id]=run; r.runOwners[id]=c.handle; return result(c.env,id);
  }
  if (m=="poll" || m=="pollHost") {
    std::vector<uint8_t> buffer(16384); size_t size=0; int32_t code=0;
    const auto poll=[&] {
      if (m=="poll") return r.core.symbol<decltype(&mako_poll_event)>("mako_poll_event")(
        get(r.runs,c.handle),buffer.data(),buffer.size(),&size);
      return r.core.symbol<decltype(&mako_poll_host_tool)>("mako_poll_host_tool")(
        get(r.engines,c.handle),buffer.data(),buffer.size(),&size);
    };
    code=poll();
    if (code==MAKO_POLL_BUFFER_TOO_SMALL) {
      if (size>32*1024*1024) throw std::runtime_error("Core event exceeds host resource limit");
      buffer.resize(size); code=poll();
    }
    check(r,code);
    auto value=result(c.env,c.handle,code==MAKO_POLL_OK ? std::string(reinterpret_cast<char*>(buffer.data()),size) : "");
    set(c.env,value,"code",number(c.env,code)); return value;
  }
  if (m=="complete") {
    check(r,r.core.symbol<decltype(&mako_complete_host_tool)>("mako_complete_host_tool")(get(r.engines,c.handle),
      reinterpret_cast<const uint8_t*>(c.extra.data()),c.extra.size(),reinterpret_cast<const uint8_t*>(c.request.data()),c.request.size()));
    return result(c.env,c.handle);
  }
  if (m=="export" || m=="conversation") {
    std::vector<uint8_t> buffer(16384); size_t size=0; int32_t code=0;
    auto run=[&] {
      if (m=="export") return r.core.symbol<decltype(&mako_export)>("mako_export")(
        get(r.engines,c.handle),MAKO_EXPORT_ALL,buffer.data(),buffer.size(),&size);
      return r.core.symbol<decltype(&mako_conversation_page)>("mako_conversation_page")(
        get(r.engines,c.handle),c.extra.empty() ? 0 : std::stoull(c.extra),1000,buffer.data(),buffer.size(),&size);
    };
    code=run(); if (code==MAKO_ERR_BUFFER_TOO_SMALL) { if(size>64*1024*1024) throw std::runtime_error("Core export exceeds host limit"); buffer.resize(size); code=run(); }
    check(r,code); return result(c.env,c.handle,std::string(reinterpret_cast<char*>(buffer.data()),size));
  }
  if (m=="status") {
    auto code=r.core.symbol<decltype(&mako_task_status)>("mako_task_status")(get(r.engines,c.handle));
    check(r,code); auto value=result(c.env,c.handle); set(c.env,value,"code",number(c.env,code)); return value;
  }
  if (m=="cancel") {
    check(r,r.core.symbol<decltype(&mako_cancel)>("mako_cancel")(get(r.runs,c.handle))); return result(c.env,c.handle);
  }
  if (m=="releaseRun") {
    auto owner=get(r.runOwners,c.handle);
    if (r.core.symbol<decltype(&mako_task_status)>("mako_task_status")(get(r.engines,owner))==MAKO_STATUS_RUNNING)
      throw std::runtime_error("Cannot release a running Mako run; cancel and drain it first");
    r.core.symbol<decltype(&mako_run_destroy)>("mako_run_destroy")(get(r.runs,c.handle));
    r.runs.erase(c.handle); r.runOwners.erase(c.handle); return result(c.env);
  }
  if (m=="releaseEngine") {
    for (auto [run,owner]:r.runOwners) if (owner==c.handle) throw std::runtime_error("Release run before engine");
    r.core.symbol<decltype(&mako_engine_destroy)>("mako_engine_destroy")(get(r.engines,c.handle));
    r.engines.erase(c.handle); return result(c.env);
  }
  throw std::runtime_error("Unknown core operation");
}
}
