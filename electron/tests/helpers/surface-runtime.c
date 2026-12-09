#include "iot_device.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static iot_device *device;
static iot_device_error error;
static char output[262144];
static unsigned request_id;

static void require(int condition, const char *message) {
    if (!condition) {
        fprintf(stderr, "surface runtime: %s (%.*s)\n", message,
                (int)error.message.len, error.message.data);
        exit(1);
    }
}

static void drain(const char *expected) {
    iot_device_bytes frame;
    size_t used = 0;
    while (iot_device_poll_tx(device, &frame, &error)) {
        require(used + frame.len + 2 < sizeof(output), "output capacity");
        memcpy(output + used, frame.data, frame.len);
        used += frame.len;
        output[used++] = '\n';
    }
    output[used] = '\0';
    require(error.code == IOT_DEVICE_STATUS_OK, "poll tx");
    require(strstr(output, "\"err\"") == NULL, "unexpected device error");
    require(expected == NULL || strstr(output, expected) != NULL, "expected authoritative event");
}

static void feed(const char *method, const char *params) {
    char frame[4096];
    unsigned id = ++request_id;
    int length = snprintf(frame, sizeof(frame),
        "{\"source\":{\"role\":\"client\",\"id\":\"electron-check\"},"
        "\"target\":{\"role\":\"device\",\"id\":\"isolated-device\"},"
        "\"kind\":\"req\",\"request_id\":%u,\"payload\":{\"request_id\":%u,"
        "\"method\":\"%s\",\"params\":%s}}", id, id, method, params);
    require(length > 0 && (size_t)length < sizeof(frame), "encode request");
    require(iot_device_feed_rx(device, (const uint8_t *)frame, (size_t)length, &error), "feed request");
}

int main(int argc, char **argv) {
    iot_device_host_action action;
    size_t length, snapshot_length;
    long size;
    uint8_t *bytes;
    FILE *file;
    require(argc == 2 || argc == 3, "JobArtifact path");
    file = fopen(argv[1], "rb"); require(file != NULL, "open JobArtifact");
    require(fseek(file, 0, SEEK_END) == 0, "seek job");
    size = ftell(file); require(size > 0, "job bytes");
    rewind(file); bytes = malloc((size_t)size); require(bytes != NULL, "allocate job");
    length = fread(bytes, 1, (size_t)size, file); fclose(file);
    require(length == (size_t)size, "read exact job");
    device = iot_device_new("{\"device_id\":\"isolated-device\",\"runtime_id\":\"surface-check\",\"time_scale\":1}", &error);
    require(device != NULL, "create formal C virtual runtime");
    require(iot_device_tick(device, 0, &error), "initial tick");
    feed("device.device.get_status", "{}"); drain("device.jog.position");
    feed("device.job.download", "{\"file_url\":\"http://127.0.0.1/isolated-job\"}"); drain("\"phase\":\"downloading\"");
    require(iot_device_poll_host_action(device, &action, &error) && action.kind == IOT_DEVICE_HOST_ACTION_DOWNLOAD, "download action");
    require(iot_device_download_progress(device, action.job_id, length, true, length, &error), "exact downloaded bytes"); drain(NULL);
    require(iot_device_download_complete(device, action.job_id, &error), "download completion"); drain("\"phase\":\"downloaded\"");
    feed("device.job.load", "{\"job_id\":\"surface-check-job-1\"}"); drain(NULL);
    require(iot_device_poll_host_action(device, &action, &error) && action.kind == IOT_DEVICE_HOST_ACTION_LOAD_GCODE, "load action");
    require(iot_device_load_gcode(device, action.job_id, bytes, length, &error), "parse exact SDK surface G-code"); drain("\"phase\":\"loaded\"");
    feed("device.device.home", "{}"); drain(NULL);
    require(iot_device_tick(device, 500, &error), "home tick"); drain("\"homing\":\"homed\"");
    const char *ready = strstr(output, "\"ready_seq\":\"");
    char ready_seq[21], start[160];
    require(ready && sscanf(ready, "\"ready_seq\":\"%20[0-9]", ready_seq) == 1, "device readiness");
    (void)snprintf(start, sizeof(start), "{\"job_id\":\"surface-check-job-1\","
                   "\"runtime_id\":\"surface-check\",\"ready_seq\":\"%s\"}", ready_seq);
    feed("device.job.start", start); drain("\"phase\":\"running\"");
    if (argc == 3) {
        for (uint64_t time = 1000; time <= 3600000; time += 500) {
            require(iot_device_tick(device, time, &error), "finish tick");
            drain(NULL);
            if (strstr(output, "\"phase\":\"finished\"") && strstr(output, "\"percent\":100")) {
                puts("surface-runtime: finished 100%");
                free(bytes); iot_device_free(device);
                return 0;
            }
        }
        require(0, "finished 100% not reported");
    }
    require(iot_device_tick(device, 1500, &error), "parsed motion tick"); drain("device.job.progress");
    require(iot_device_snapshot_json(device, (uint8_t *)output, sizeof(output) - 1, &snapshot_length, &error), "snapshot");
    output[snapshot_length] = '\0';
    require(strstr(output, "\"phase\":\"running\"") != NULL, "parsed job remains active");
    puts(output);
    feed("device.job.cancel", "{\"job_id\":\"surface-check-job-1\"}"); drain("\"phase\":\"cancelled\"");
    free(bytes); iot_device_free(device);
    puts("surface-runtime: exact SDK bytes loaded, homed, running, progressed, cancelled");
    return 0;
}
