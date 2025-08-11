#pragma once
#include "Config.h"

/* ---------- Status & Exception ---------- */
class Status {
public:
    enum Code {
        // 1xx
        CONTINUE = 100, SWITCHING_PROTOCOLS = 101,
        // 2xx
        OK = 200, CREATED = 201, NO_CONTENT = 204,
        // 4xx
        BAD_REQUEST = 400, NOT_FOUND = 404,
        METHOD_NOT_ALLOWED = 405, REQUEST_TIMEOUT = 408,
        HTTP_VERSION_NOT_SUPPORTED = 505,
        // 5xx
        INTERNAL_SERVER_ERROR = 500, SERVICE_UNAVAILABLE = 503
    };

    static const map<Code, string>& text();
    explicit Status(Code c = OK) : code(c) {}
    string extract() const { return to_string(code) + " " + text().at(code); }
    Code code;
};

class HTTP_Exception : public exception, public Status {
public:
    HTTP_Exception(Code c, string  msg = {}) : Status(c), msg(std::move(msg)) {}
    const char* what() const noexcept override { return msg.c_str(); }
    string msg;
};

/* ---------- File utilities ---------- */
class FileUtils {
public:
    static constexpr auto ROOT_DIR = "C:/temp/";
    static constexpr auto PAGES_PREFIX = "pages";
    static constexpr auto PATH_SEP = '\\';
    static constexpr auto POSIX_SEP = '/';
    static constexpr bool APPEND = true;
    static constexpr bool OVERWRITE = false;

    static void   read(const string& path, string& out);
    static void   write(const string& path, const string& body, bool append = OVERWRITE);
    static void   erase(const string& path);
    static string listPages();
private:
    static char   sep(const string& p);
    static void   ensurePath(const string& path);
    static void   checkExists(const string& path);
};

/* ---------- HTTP request ---------- */
class HttpRequest {
public:
    enum Method { GET, PUT, POST, DELETE_, PATCH, HEAD, OPTIONS, TRACE };
    void parse(const char* raw);
    // parsed fields:
    Method                method;
    string                path;
    string                version;
    map<string, string>    query;
    map<string, string>    headers;
    string                body;
    Status                status{ Status::OK };
    string                errMsg;
private:
    static const map<string, Method> str2method;
};

/* ---------- HTTP response ---------- */
class HttpResponse {
public:
    explicit HttpResponse(const HttpRequest& req);
    string  extract();
    string  statusCode() const { return status.extract(); }
private:
    /* helpers */
    void handleGET();
    void handlePUT();
    void handleDELETE();
    static void badUrl() { throw HTTP_Exception(Status::BAD_REQUEST, "Invalid URL"); }

    string          version = "HTTP/1.1";
    Status          status{ Status::OK };
    map<string, string> headers;
    string          body;
    const HttpRequest& request;
};
