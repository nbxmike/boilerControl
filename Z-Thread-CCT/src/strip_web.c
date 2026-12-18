#include "strip_web.h"
#include "topic_storage.h"

#include <zephyr/kernel.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/logging/log.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define WEB_BODY_CAPACITY 128 /* Maximum bytes accepted in a fragmented POST body. */
#define WEB_STATUS_CAPACITY 512 /* Maximum serialized JSON status response size. */
LOG_MODULE_REGISTER(strip_web, LOG_LEVEL_INF);

K_MUTEX_DEFINE(webStatusMutex); /**< Protects status snapshots shared with HTTP callbacks. */
K_MSGQ_DEFINE(webCommands, sizeof(Strip_web_command_t), 4, 4); /**< Bounded queue for web light commands. */
static Strip_web_status_t webStatus; /**< Latest network, MQTT, and light status served by HTTP. */
static uint32_t nextCommandId; /**< Monotonic identifier assigned to queued light commands. */
static uint16_t webPort = 80; /**< HTTP service port. */

HTTP_SERVER_REGISTER_HEADER_CAPTURE(stripRequestHeader, "X-Strip-Request"); /**< Captured request authorization header. */

static const char page[] /**< Embedded status and light-control web page. */ =
    "<!doctype html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>CCT strip</title><link rel='icon' href='data:,'><style>body{background:#000;color:#fff;font:16px sans-serif;max-width:48em;"
    "margin:2em auto;padding:0 1em}input,button{background:#000;color:#fff;border:1px solid #fff;"
    "font:inherit;padding:.4em;margin:.2em}input{width:12em}dt{font-weight:bold}dd{margin:0 0 .6em}"
    "fieldset{border:1px solid #fff;margin:1em 0}pre{white-space:pre-wrap}</style></head><body>"
    "<h1>CCT strip</h1><p>Trusted LAN only: this page has no login.</p><dl>"
    "<dt>Network IP / mask / router</dt><dd id='net'>Loading</dd>"
    "<dt>MQTT broker IP / port / connection / topic</dt><dd id='mqtt'></dd>"
    "<dt>LED power / brightness / color temperature</dt><dd id='led'></dd>"
    "<dt>Time (UTC) / last NTP query</dt><dd id='clock'></dd></dl>"
    "<fieldset><legend>Set light</legend><label>Power (ON or OFF) <input id='power' type='text'></label><br>"
    "<label>Brightness (1-254) <input id='brightness' type='text' inputmode='numeric'></label><br>"
    "<label>Color temperature (153-500 mireds) <input id='ct' type='text' inputmode='numeric'></label><br>"
    "<button id='apply' type='button'>Apply</button></fieldset>"
    "<fieldset><legend>MQTT topic</legend><label>Major topic <input id='root' type='text' maxlength='40'></label>"
    "<p id='topic-warning' role='status' aria-live='polite'></p>"
    "<button id='save' type='button'>Save and restart</button><p>Changing this breaks existing automation topics. "
    "Old retained discovery/state may need manual removal.</p></fieldset><pre id='message'></pre>"
    "<script>const e=id=>document.getElementById(id);"
    "let pending=0,editing=false,topicEditing=false,topicLoaded=false,storedTopicValid=false;"
    "function validTopic(root){return root.length>0&&root.length<=40&&!/[^A-Za-z0-9_-]/.test(root)}"
    "function checkTopic(){e('topic-warning').textContent=!topicLoaded&&!topicEditing?"
    "'Topic unavailable; MQTT cannot start until it can be loaded.':"
    "(topicEditing?validTopic(e('root').value):storedTopicValid)?'':"
    "'Invalid topic. '+(topicEditing?'If saved, MQTT':'MQTT')+"
    "' will not work until corrected. Use 1-40 ASCII letters, digits, underscores or hyphens.'}"
    "e('root').oninput=()=>{topicEditing=true;checkTopic()};"
    "for(let id of ['power','brightness','ct'])e(id).oninput=()=>editing=true;"
    "function value(id,v){if(document.activeElement!==e(id))e(id).value=v}"
    "async function refresh(){try{let r=await fetch('/api/status',{cache:'no-store'});"
    "if(!r.ok)throw Error('Status '+r.status);let s=await r.json();"
    "e('net').textContent=s.ip+' / '+s.mask+' / '+s.gateway;"
    "e('mqtt').textContent=s.broker+' / '+s.port+' / '+(s.mqtt?'Connected':'Disconnected')+' / '+s.root;"
    "e('led').textContent=(s.power?'ON':'OFF')+' / '+s.brightness+' / '+s.ct+' mireds';"
    "e('clock').textContent=(s.utc||'Not synchronized')+' / '+s.ntp;"
    "if(!pending&&!editing){value('power',s.power?'ON':'OFF');value('brightness',s.brightness);value('ct',s.ct)}"
    "if(s.root_available&&!topicEditing){let b=Uint8Array.from(s.root_hex.match(/../g)||[],x=>parseInt(x,16));"
    "let root=new TextDecoder('utf-8',{ignoreBOM:true}).decode(b);"
    "e('root').value=root;storedTopicValid=validTopic(root);topicLoaded=true}checkTopic();"
    "if(pending&&s.completed===pending){e('message').textContent=s.result===0?'Light updated.':"
    "'Light update failed (error '+s.result+').';editing=s.result!==0;pending=0;e('apply').disabled=false}"
    "else if(pending&&s.completed>pending){e('message').textContent='Command result unavailable; check LED status.';"
    "pending=0;e('apply').disabled=false}"
    "}catch(x){e('message').textContent='Status unavailable: '+x.message}}"
    "async function post(path,body){let r=await fetch(path,{method:'POST',headers:{'X-Strip-Request':'1',"
    "'Content-Type':'text/plain'},body});let t=await r.text();if(!r.ok)throw Error(t||r.status);return t}"
    "e('apply').onclick=async()=>{let p=e('power').value.trim().toUpperCase(),b=e('brightness').value.trim(),"
    "c=e('ct').value.trim();if(!/^(ON|OFF)$/.test(p)||!/^\\d+$/.test(b)||+b<1||+b>254||"
    "!/^\\d+$/.test(c)||+c<153||+c>500){e('message').textContent='Use ON/OFF, brightness 1-254, "
    "and temperature 153-500.';return}try{e('apply').disabled=true;let x=JSON.parse(await post('/api/light',"
    "p+' '+b+' '+c));pending=x.request;e('message').textContent='Command queued; waiting for device.';"
    "await refresh()}catch(x){e('apply').disabled=false;e('message').textContent='Failed: '+x.message}};"
    "e('save').onclick=async()=>{let root=e('root').value;"
    "if(new TextEncoder().encode(root).length>40){e('message').textContent='Topic exceeds 40 bytes and cannot be saved.';return}"
    "if(!confirm('Save topic and restart? Existing automations must be updated.'+"
    "(validTopic(root)?'':' This topic is invalid; MQTT will not work until corrected.')))return;"
    "try{e('message').textContent=await post('/api/topic',root)}catch(x){e('message').textContent='Failed: '+x.message}};"
    "refresh();setInterval(refresh,2000);</script></body></html>";

static struct http_resource_detail_static pageDetail /**< Static resource descriptor for the embedded page. */ = {
    .common = { .type = HTTP_RESOURCE_TYPE_STATIC, .bitmask_of_supported_http_methods = BIT(HTTP_GET),
                .content_type = "text/html; charset=utf-8" },
    .static_data = page,
    .static_data_len = sizeof(page) - 1,
};

/** Reboots after a successful topic update has been returned to the browser. */
static void rebootWork(struct k_work *work)
{
    ARG_UNUSED(work);
    sys_reboot(SYS_REBOOT_COLD);
}
K_WORK_DELAYABLE_DEFINE(rebootTimer, rebootWork); /**< Delayed reboot scheduled after topic changes. */

/** Replaces the web status snapshot while preserving the latest command result. */
void Strip_webSetStatus(const Strip_web_status_t *status)
{
    k_mutex_lock(&webStatusMutex, K_FOREVER);
    uint32_t completedId = webStatus.completedId;
    int commandResult = webStatus.commandResult;
    webStatus = *status;
    webStatus.completedId = completedId;
    webStatus.commandResult = commandResult;
    k_mutex_unlock(&webStatusMutex);
}

/** Removes one pending light command without waiting for the HTTP client. */
bool Strip_webTakeCommand(Strip_web_command_t *command)
{
    return k_msgq_get(&webCommands, command, K_NO_WAIT) == 0;
}

/** Records the completion result associated with a queued web command. */
void Strip_webCompleteCommand(uint32_t id, int result)
{
    k_mutex_lock(&webStatusMutex, K_FOREVER);
    webStatus.completedId = id;
    webStatus.commandResult = result;
    k_mutex_unlock(&webStatusMutex);
}

/** Serializes the latest status snapshot as the web API JSON response. */
static int statusHandler(struct http_client_ctx *client, enum http_transaction_status status,
                         const struct http_request_ctx *request, struct http_response_ctx *response, void *data)
{
    static char body[WEB_STATUS_CAPACITY]; /**< Shared response buffer for the single HTTP client. */
    Strip_web_status_t snapshot;
    char rootHex[2 * STRIP_TOPIC_ROOT_CAPACITY - 1];
    static const char hex[] = "0123456789abcdef"; /**< Lowercase hexadecimal digits for topic encoding. */
    int length;
    ARG_UNUSED(client);
    ARG_UNUSED(request);
    ARG_UNUSED(data);
    if (status != HTTP_SERVER_REQUEST_DATA_FINAL)
    {
        return 0;
    }
    k_mutex_lock(&webStatusMutex, K_FOREVER);
    snapshot = webStatus;
    k_mutex_unlock(&webStatusMutex);
    size_t rootLength = strlen(snapshot.configuredRoot);
    for (size_t i = 0; i < rootLength; ++i)
    {
        uint8_t byte = (uint8_t)snapshot.configuredRoot[i];
        rootHex[2 * i] = hex[byte >> 4];
        rootHex[2 * i + 1] = hex[byte & 0x0f];
    }
    rootHex[2 * rootLength] = '\0';
    length = snprintf(body, sizeof(body),
                      "{\"ip\":\"%s\",\"mask\":\"%s\",\"gateway\":\"%s\",\"broker\":\"%s\","
                      "\"port\":%u,\"mqtt\":%s,\"root\":\"%s\",\"root_available\":%s,\"root_hex\":\"%s\","
                      "\"power\":%s,\"brightness\":%u,"
                      "\"ct\":%u,\"utc\":%s,\"ntp\":\"%s\",\"completed\":%u,\"result\":%d}",
                      snapshot.ip, snapshot.mask, snapshot.gateway, snapshot.broker, snapshot.port,
                      snapshot.mqttUp ? "true" : "false", snapshot.root,
                      snapshot.configuredRootAvailable ? "true" : "false", rootHex,
                      snapshot.light.power ? "true" : "false",
                      snapshot.light.brightness, snapshot.light.colorTemp, snapshot.utcJson,
                      snapshot.ntpResult == 1 ? "Reply" : snapshot.ntpResult == 2 ? "No reply" : "Not queried",
                      (unsigned int)snapshot.completedId, snapshot.commandResult);
    if (length < 0 || (size_t)length >= sizeof(body))
    {
        return -ENOSPC;
    }
    response->status = HTTP_200_OK;
    response->body = (const uint8_t *)body;
    response->body_len = (size_t)length;
    response->final_chunk = true;
    return 0;
}

static struct http_resource_detail_dynamic statusDetail /**< Dynamic GET resource for /api/status. */ = {
    .common = { .type = HTTP_RESOURCE_TYPE_DYNAMIC, .bitmask_of_supported_http_methods = BIT(HTTP_GET),
                .content_type = "application/json" },
    .cb = statusHandler,
};

/** Handles authorized fragmented POST requests for light or topic updates. */
static int actionHandler(struct http_client_ctx *client, enum http_transaction_status status,
                         const struct http_request_ctx *request, struct http_response_ctx *response, void *data)
{
    static char body[WEB_BODY_CAPACITY]; /**< Accumulates one fragmented POST body. */
    static char reply[128]; /**< Response text retained until the HTTP transaction completes. */
    static size_t length; /**< Number of request bytes accumulated so far. */
    static bool authorized; /**< True when the required request header was present. */
    static bool tooLong; /**< True when the accumulated request exceeds body capacity. */
    static bool restartAfterResponse; /**< Requests a reboot after a successful topic response. */
    bool topicAction = data != NULL;
    int result = 0;
    ARG_UNUSED(client);

    if (status == HTTP_SERVER_TRANSACTION_ABORTED || status == HTTP_SERVER_TRANSACTION_COMPLETE)
    {
        if (status == HTTP_SERVER_TRANSACTION_COMPLETE && restartAfterResponse)
        {
            int scheduled = k_work_schedule(&rebootTimer, K_SECONDS(2));
            if (scheduled < 0)
            {
                LOG_ERR("Topic saved but restart scheduling failed: %d", scheduled);
            }
        }
        length = 0;
        authorized = false;
        tooLong = false;
        restartAfterResponse = false;
        return 0;
    }
    if (request->headers_status == HTTP_HEADER_STATUS_OK)
    {
        for (size_t i = 0; i < request->header_count; ++i)
        {
            if (strcasecmp(request->headers[i].name, "X-Strip-Request") == 0 &&
                strcmp(request->headers[i].value, "1") == 0)
            {
                authorized = true;
            }
        }
    }
    if (request->data_len > sizeof(body) - 1 - length)
    {
        tooLong = true;
    }
    else if (!tooLong && request->data_len > 0)
    {
        memcpy(body + length, request->data, request->data_len);
        length += request->data_len;
    }
    if (status != HTTP_SERVER_REQUEST_DATA_FINAL)
    {
        return 0;
    }
    body[length] = '\0';
    response->status = HTTP_400_BAD_REQUEST;
    if (!authorized || tooLong || memchr(body, '\0', length) != NULL)
    {
        snprintf(reply, sizeof(reply), "Invalid request.");
    }
    else if (topicAction)
    {
        result = Strip_topicStorageSave(body);
        if (result == 0)
        {
            restartAfterResponse = true;
            response->status = HTTP_200_OK;
            snprintf(reply, sizeof(reply), "Topic saved. Restarting; reload this page after reconnecting.");
        }
        if (result < 0)
        {
            snprintf(reply, sizeof(reply), "Topic save/restart failed: %d", result);
        }
    }
    else
    {
        Strip_web_command_t command = { 0 };
        if (Strip_parseWebLight(body, &command.state) < 0)
        {
            snprintf(reply, sizeof(reply), "Invalid light settings.");
        }
        else
        {
            command.id = ++nextCommandId;
            if (command.id == 0)
            {
                command.id = ++nextCommandId;
            }
            result = k_msgq_put(&webCommands, &command, K_NO_WAIT);
            if (result == 0)
            {
                response->status = HTTP_202_ACCEPTED;
                snprintf(reply, sizeof(reply), "{\"request\":%u}", (unsigned int)command.id);
            }
            else
            {
                response->status = HTTP_503_SERVICE_UNAVAILABLE;
                snprintf(reply, sizeof(reply), "Command queue is full.");
            }
        }
    }
    response->body = (const uint8_t *)reply;
    response->body_len = strlen(reply);
    response->final_chunk = true;
    return 0;
}

static struct http_resource_detail_dynamic lightDetail /**< Dynamic POST resource for /api/light. */ = {
    .common = { .type = HTTP_RESOURCE_TYPE_DYNAMIC, .bitmask_of_supported_http_methods = BIT(HTTP_POST),
                .content_type = "application/json" },
    .cb = actionHandler,
};
static struct http_resource_detail_dynamic topicDetail /**< Dynamic POST resource for /api/topic. */ = {
    .common = { .type = HTTP_RESOURCE_TYPE_DYNAMIC, .bitmask_of_supported_http_methods = BIT(HTTP_POST),
                .content_type = "text/plain" },
    .cb = actionHandler,
    .user_data = &webPort,
};

HTTP_SERVICE_DEFINE(stripWebService, NULL, &webPort, 1, 2, NULL, NULL, NULL); /**< Embedded HTTP service. */
HTTP_RESOURCE_DEFINE(stripPage, stripWebService, "/", &pageDetail); /**< Serves the control page at /. */
HTTP_RESOURCE_DEFINE(stripStatus, stripWebService, "/api/status", &statusDetail); /**< Serves status JSON. */
HTTP_RESOURCE_DEFINE(stripLight, stripWebService, "/api/light", &lightDetail); /**< Accepts light-control POSTs. */
HTTP_RESOURCE_DEFINE(stripTopic, stripWebService, "/api/topic", &topicDetail); /**< Accepts topic-setting POSTs. */

/** Starts the embedded HTTP server. */
int Strip_webStart(void)
{
    return http_server_start();
}
