// The std modules list what they open (resources.h): each call takes the struct that the open
// returned, in an array of one (a struct itself cannot cross to C++), and names its closer.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "runtime/http_client.h"
#include "runtime/http_server.h"
#include "runtime/net.h"
#include "runtime/process.h"
#include "runtime/resources.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cstring>

namespace saqut::rt {

namespace {

void own(void *array, ResourceCloser close) {
    stackHeadroom();
    auto *one = static_cast<ArrayHeader *>(array);
    const ObjHeader *carrier = *static_cast<ObjHeader **>(one->data);
    int64_t handle;
    std::memcpy(&handle, reinterpret_cast<const char *>(carrier) + carrier->desc->fields[0].offset,
                sizeof handle);
    // mutation 1003: nothing is listed
    if (compilerMutation() != 1003)
        resourceOwn(close, handle, carrier);
}

} // namespace

extern "C" {

void rt_resource_file(void *value) { own(value, rt_fs_file_close); }
void rt_resource_connection(void *value) { own(value, netCloseConnection); }
void rt_resource_listener(void *value) { own(value, netCloseListener); }
void rt_resource_http_server(void *value) { own(value, httpClose); }
void rt_resource_http_exchange(void *value) { own(value, httpAbandon); }
void rt_resource_http_body(void *value) { own(value, httpAbandon); }
void rt_resource_http_incoming(void *value) { own(value, httpClientClose); }
void rt_resource_process(void *value) { own(value, processAbandon); }

} // extern "C"

} // namespace saqut::rt
