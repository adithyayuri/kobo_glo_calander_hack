#include "http.h"
#include "log.h"

#include <cstdio>
#include <cstring>

#include <curl/curl.h>

namespace {

const size_t kMaxResponse = 5 * 1024 * 1024; // 5 MB cap (spec section 12)

size_t writeCb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    size_t total = size * nmemb;
    std::string *out = static_cast<std::string *>(userdata);
    if (out->size() + total > kMaxResponse) return 0; // abort the transfer
    out->append(ptr, total);
    return total;
}

int progressCb(void *userdata, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    const std::atomic<bool> *flag = static_cast<const std::atomic<bool> *>(userdata);
    return (flag && !flag->load()) ? 1 : 0;
}

struct curl_slist *makeHeaders(const std::vector<HttpHeader> &headers) {
    struct curl_slist *list = nullptr;
    for (const auto &h : headers) {
        std::string line = h.name + ": " + h.value;
        list = curl_slist_append(list, line.c_str());
    }
    return list;
}

} // namespace

HttpClient::HttpClient() {
    logMsg("HttpClient::HttpClient: before curl_global_init");
    curl_global_init(CURL_GLOBAL_DEFAULT);
    logMsg("HttpClient::HttpClient: after curl_global_init, before curl_easy_init");
    curl_ = curl_easy_init();
    logMsg("HttpClient::HttpClient: after curl_easy_init, curl_=%p", curl_);
}

HttpClient::~HttpClient() {
    if (curl_) curl_easy_cleanup(static_cast<CURL *>(curl_));
    curl_global_cleanup();
}

HttpResponse HttpClient::request(const std::string &method,
                                 const std::string &url,
                                 const std::string &body,
                                 const std::vector<HttpHeader> &headers) {
    HttpResponse resp;
    CURL *curl = static_cast<CURL *>(curl_);
    if (!curl) {
        resp.error = "curl init failed";
        return resp;
    }

    // Credentials only ever go to iCloud hosts over HTTPS.
    bool https = url.compare(0, 8, "https://") == 0;
    if (!https) {
        resp.error = "refusing non-HTTPS URL";
        return resp;
    }

    curl_easy_reset(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp.body);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, static_cast<long>(connectSec_));
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(totalSec_));
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "kobocal/1.0");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    // Keep the request method across redirects.
    curl_easy_setopt(curl, CURLOPT_POSTREDIR, CURL_REDIR_POST_ALL);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    if (!ca_.empty()) curl_easy_setopt(curl, CURLOPT_CAINFO, ca_.c_str());
    if (!user_.empty())
        curl_easy_setopt(curl, CURLOPT_USERPWD,
                         (user_ + ":" + pass_).c_str());

    if (abort_) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progressCb);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, abort_);
    }
    if (!body.empty()) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                         static_cast<long>(body.size()));
    }

    struct curl_slist *hdrs = makeHeaders(headers);
    if (hdrs) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);

    CURLcode rc = curl_easy_perform(curl);
    if (rc != CURLE_OK) {
        resp.error = curl_easy_strerror(rc);
    }
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &resp.status);

    if (hdrs) curl_slist_free_all(hdrs);
    return resp;
}

std::string HttpClient::resolveUrl(const std::string &base,
                                   const std::string &href) {
    if (href.empty()) return base;
    if (href.compare(0, 8, "https://") == 0 ||
        href.compare(0, 7, "http://") == 0)
        return href;

    // Split the base into scheme://host and path.
    size_t schemeEnd = base.find("://");
    if (schemeEnd == std::string::npos) return href;
    size_t hostStart = schemeEnd + 3;
    size_t pathStart = base.find('/', hostStart);
    std::string origin =
        (pathStart == std::string::npos) ? base : base.substr(0, pathStart);
    std::string path =
        (pathStart == std::string::npos) ? std::string("/") : base.substr(pathStart);

    if (href[0] == '/') return origin + href;

    // Relative to the current directory.
    size_t slash = path.find_last_of('/');
    std::string dir = (slash == std::string::npos) ? std::string("/")
                                                   : path.substr(0, slash + 1);
    return origin + dir + href;
}
