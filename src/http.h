#ifndef HTTP_H
#define HTTP_H

#include <atomic>
#include <string>
#include <vector>

struct HttpHeader {
    std::string name;
    std::string value;
};

struct HttpResponse {
    long status = 0;
    std::string body;
    std::string error;

    bool ok() const { return status >= 200 && status < 300; }
};

// Thin libcurl wrapper: HTTPS only, TLS verification always on, bounded
// response size, connect/total timeouts (spec sections 6 and 12).
class HttpClient {
public:
    HttpClient();
    ~HttpClient();

    void setCaBundle(const std::string &path) { ca_ = path; }
    void setCredentials(const std::string &user, const std::string &pass) {
        user_ = user;
        pass_ = pass;
    }
    void setTimeout(int connectSec, int totalSec) {
        connectSec_ = connectSec;
        totalSec_ = totalSec;
    }
    // When set and the flag becomes false, an in-flight transfer is aborted
    // within a fraction of a second (used to keep exit responsive).
    void setAbortFlag(const std::atomic<bool> *flag) { abort_ = flag; }

    HttpResponse request(const std::string &method, const std::string &url,
                         const std::string &body = std::string(),
                         const std::vector<HttpHeader> &headers =
                             std::vector<HttpHeader>());

    static std::string resolveUrl(const std::string &base,
                                  const std::string &href);

private:
    void *curl_ = nullptr;
    std::string ca_;
    std::string user_;
    std::string pass_;
    int connectSec_ = 15;
    int totalSec_ = 45;
    const std::atomic<bool> *abort_ = nullptr;
};

#endif // HTTP_H
