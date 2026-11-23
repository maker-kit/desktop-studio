#include "native.hpp"
#include <algorithm>

namespace cavo {
static std::string take(Runtime& runtime, maker_buffer& buffer) {
  std::string value(reinterpret_cast<char*>(buffer.ptr), buffer.len);
  runtime.maker.symbol<decltype(&maker_buffer_free)>("maker_buffer_free")(runtime.sdk,&buffer);
  return value;
}
static void check(Runtime& runtime, maker_status status) {
  if (status == MAKER_STATUS_OK) return;
  maker_buffer error{};
  runtime.maker.symbol<decltype(&maker_last_error)>("maker_last_error")(&error);
  throw std::runtime_error("maker:" + std::to_string(status) + ":" + take(runtime,error));
}
napi_value makerCall(Call& c) {
  auto& r = c.runtime; const auto& m = c.method; maker_buffer output{}; maker_status status{};
  auto project = [&] { return get(r.projects,c.handle); };
  if (m == "capabilities") {
    check(r,r.maker.symbol<decltype(&maker_sdk_capabilities)>("maker_sdk_capabilities")(r.sdk,&output));
    return result(c.env,0,take(r,output));
  }
  if (m == "open") {
    maker_project* next{};
    status = r.maker.symbol<decltype(&maker_project_open)>("maker_project_open")(r.sdk,bytes(c.request),&next,&output);
    auto json = take(r,output); check(r,status);
    auto id = ++r.sequence; r.projects[id] = next; return result(c.env,id,json);
  }
  if (m == "releaseProject") {
    check(r,r.maker.symbol<decltype(&maker_project_release)>("maker_project_release")(project()));
    r.projects.erase(c.handle); return result(c.env);
  }
  if (m == "scene" || m == "check") {
    using Fn = maker_status(*)(maker_project*,maker_buffer*);
    status = r.maker.symbol<Fn>(m == "scene" ? "maker_project_scene" : "maker_project_check")(project(),&output);
  } else if (m == "apply" || m == "save" || m == "checkout" || m == "refresh" || m == "generateFurniture") {
    const char* symbol = m == "apply" ? "maker_project_apply" : m == "save" ? "maker_project_save" :
      m == "checkout" ? "maker_project_checkout" : m == "refresh" ? "maker_project_refresh" : "maker_project_generate_furniture";
    using Fn = maker_status(*)(maker_project*,maker_bytes,maker_buffer*);
    status = r.maker.symbol<Fn>(symbol)(project(),bytes(c.request),&output);
  } else if (m == "startImportAsset" || m == "startImportGltf" || m == "startSetCover") {
    using Fn = maker_status(*)(maker_project*,maker_bytes,maker_bytes,maker_task**);
    const char* symbol = m == "startImportAsset" ? "maker_project_start_import_asset" :
      m == "startImportGltf" ? "maker_project_start_import_gltf" : "maker_project_start_set_cover";
    maker_task* task{}; check(r,r.maker.symbol<Fn>(symbol)(project(),bytes(c.request),{c.data,c.size},&task));
    auto id = ++r.sequence; r.tasks[id] = task; return result(c.env,id);
  } else if (m == "startImportArchive") {
    maker_task* task{};
    check(r,r.maker.symbol<decltype(&maker_sdk_start_import_archive)>("maker_sdk_start_import_archive")(r.sdk,bytes(c.request),&task));
    auto id = ++r.sequence; r.tasks[id] = task; return result(c.env,id);
  } else if (m.starts_with("start")) {
    const std::map<std::string,const char*> symbols = {{"startCam","maker_project_start_cam"},
      {"startEngravePoints","maker_project_start_engrave_points"},{"startSampleMeshPoints","maker_project_start_sample_mesh_points"},
      {"startShapeText","maker_project_start_shape_text"},{"startTraceImage","maker_project_start_trace_image"},
      {"startExportArchive","maker_project_start_export_archive"}};
    auto found = symbols.find(m); if (found == symbols.end()) throw std::runtime_error("Unknown maker task operation");
    using Fn = maker_status(*)(maker_project*,maker_bytes,maker_task**);
    maker_task* task{}; check(r,r.maker.symbol<Fn>(found->second)(project(),bytes(c.request),&task));
    auto id = ++r.sequence; r.tasks[id] = task; return result(c.env,id);
  } else if (m == "pollTask" || m == "takeJson" || m == "takePlan") {
    const char* symbol = m == "pollTask" ? "maker_task_poll" : m == "takeJson" ? "maker_task_take_json_result" : "maker_task_take_plan";
    using Fn = maker_status(*)(maker_task*,maker_buffer*);
    status = r.maker.symbol<Fn>(symbol)(get(r.tasks,c.handle),&output);
  } else if (m == "cancelTask" || m == "releaseTask") {
    using Fn = maker_status(*)(maker_task*);
    status = r.maker.symbol<Fn>(m == "cancelTask" ? "maker_task_cancel" : "maker_task_release")(get(r.tasks,c.handle));
    if (status == MAKER_STATUS_BUSY && m == "releaseTask") { auto value = result(c.env,c.handle); set(c.env,value,"busy",number(c.env,1)); return value; }
    check(r,status); if (m == "releaseTask") r.tasks.erase(c.handle); return result(c.env);
  } else if (m == "openAsset" || m == "openCover" || m == "takePreview" || m == "takeJob") {
    maker_reader* reader{};
    if (m == "openAsset" || m == "openCover") {
      using Fn = maker_status(*)(maker_project*,maker_bytes,maker_reader**);
      status = r.maker.symbol<Fn>(m == "openAsset" ? "maker_project_open_asset_reader" : "maker_project_open_cover_reader")(project(),bytes(c.request),&reader);
    } else {
      using Fn = maker_status(*)(maker_task*,maker_reader**);
      status = r.maker.symbol<Fn>(m == "takePreview" ? "maker_task_take_preview_reader" : "maker_task_take_job_reader")(get(r.tasks,c.handle),&reader);
    }
    check(r,status); auto id=++r.sequence; r.readers[id]=reader; return result(c.env,id);
  } else if (m == "read") {
    void* data{}; napi_value buffer; constexpr size_t capacity = 1024*1024;
    napi_create_buffer(c.env,capacity,&data,&buffer); size_t read = 0;
    check(r,r.maker.symbol<decltype(&maker_reader_read)>("maker_reader_read")(get(r.readers,c.handle),{static_cast<uint8_t*>(data),capacity},&read));
    auto value=result(c.env); set(c.env,value,"buffer",buffer); set(c.env,value,"length",number(c.env,read)); return value;
  } else if (m == "releaseReader") {
    check(r,r.maker.symbol<decltype(&maker_reader_release)>("maker_reader_release")(get(r.readers,c.handle)));
    r.readers.erase(c.handle); return result(c.env);
  } else throw std::runtime_error("Unknown maker operation");
  auto json = take(r,output); check(r,status); return result(c.env,c.handle,json);
}
}
