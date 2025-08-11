#include "HttpCore.h"

/* ===== Status text ===== */
const map<Status::Code, string>& Status::text() {
    static const map<Code, string> tbl = {
        {CONTINUE,"Continue"}, {SWITCHING_PROTOCOLS,"Switching Protocols"},
        {OK,"OK"}, {CREATED,"Created"}, {NO_CONTENT,"No Content"},
        {BAD_REQUEST,"Bad Request"}, {NOT_FOUND,"Not Found"},
        {METHOD_NOT_ALLOWED,"Method Not Allowed"},
        {REQUEST_TIMEOUT,"Request Timeout"},
        {INTERNAL_SERVER_ERROR,"Internal Server Error"},
        {SERVICE_UNAVAILABLE,"Service Unavailable"},
        {HTTP_VERSION_NOT_SUPPORTED,"HTTP Version Not Supported"}
    };
    return tbl;
}

/* ===== FileUtils ===== */
char FileUtils::sep(const string& p) {
    return (p.find(PATH_SEP) != string::npos) ? PATH_SEP : POSIX_SEP;
}
void FileUtils::checkExists(const string& path) {
    if (!fs::exists(path))
        throw HTTP_Exception(Status::NOT_FOUND, "No records of \"" + path + "\"");
}
void FileUtils::ensurePath(const string& path) {
    string dir = path.substr(0, path.find_last_of(sep(path)));
    if (!fs::exists(dir)) fs::create_directories(dir);
}
void FileUtils::read(const string& path, string& out) {
    checkExists(path);
    ifstream f(path, ios::binary);
    stringstream ss; ss << f.rdbuf(); out = ss.str();
}
void FileUtils::write(const string& path, const string& body, bool append) {
    ensurePath(path);
    ofstream f(path, append ? ios::app : ios::trunc);
    f << body;
}
void FileUtils::erase(const string& path) {
    checkExists(path);
    fs::remove_all(path);
}
string FileUtils::listPages() {
    string root = string(ROOT_DIR) + PAGES_PREFIX;
    string out;

    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!fs::is_regular_file(entry.path())) continue;

        out += entry.path().filename().string();
        out += '\n';
    }
    return out;
}


/* ===== HttpRequest ===== */
const map<string, HttpRequest::Method> HttpRequest::str2method = {
    {"GET",GET},{"PUT",PUT},{"POST",POST},{"DELETE",DELETE_},
    {"PATCH",PATCH},{"HEAD",HEAD},{"OPTIONS",OPTIONS},{"TRACE",TRACE}
};
void HttpRequest::parse(const char* raw) {
    try {
        string buf(raw); body.clear(); query.clear(); headers.clear();
        string line, first, second;
        istringstream req(buf);

        /* first line */
        getline(req, line);
        istringstream ls(line);
        ls >> first; method = str2method.at(first);
        ls >> first >> version;
        if (version != "HTTP/1.1")
            throw HTTP_Exception(Status::HTTP_VERSION_NOT_SUPPORTED, "Only HTTP/1.1");

        /* path + query */
        istringstream url(first); url.ignore(1);
        getline(url, path, '?');
        while (getline(url, first, '=')) {
            getline(url, second, '&'); query[first] = second;
        }

        /* headers */
        while (req.peek() != '\n' && req.peek() != '\r' && getline(req, line)) {
            size_t c = line.find(':');
            headers[line.substr(0, c)] = line.substr(c + 2);
        }
        getline(req, body);          // remove empty
        getline(req, body, '\0');     // read body
    }
    catch (const out_of_range&) {
        status = Status(Status::METHOD_NOT_ALLOWED);
        errMsg = "Unsupported method";
    }
    catch (const HTTP_Exception& e) {
        status = Status(e.code);
        errMsg = e.msg;
    }
    catch (...) {
        status = Status(Status::INTERNAL_SERVER_ERROR);
        errMsg = "Unknown error";
    }
}

/* ===== HttpResponse ===== */
HttpResponse::HttpResponse(const HttpRequest& r) :request(r) {
    try {
        if (request.status.code != Status::OK)
            throw HTTP_Exception(request.status.code, request.errMsg);

        switch (request.method) {
        case HttpRequest::GET:    handleGET(); break;
        case HttpRequest::POST:
            if (!request.path.empty()) badUrl();
            cout << "Server [POST msg]: " << request.body << endl;
            status = Status(Status::NO_CONTENT); break;
        case HttpRequest::PUT:    handlePUT(); status = Status(Status::CREATED); break;
        case HttpRequest::DELETE_:handleDELETE(); status = Status(Status::NO_CONTENT); break;
        case HttpRequest::TRACE:
            if (!request.path.empty()) badUrl();
            body = request.body.empty() ? request.body : request.body;
            break;
        case HttpRequest::HEAD:   handleGET(); body.clear(); status = Status(Status::NO_CONTENT); break;
        case HttpRequest::OPTIONS:
            headers["Allow"] = "GET, POST, PUT, DELETE, TRACE, HEAD, OPTIONS";
            status = Status(Status::NO_CONTENT);
            break;
        default: throw HTTP_Exception(Status::SERVICE_UNAVAILABLE, "Service unavailable");
        }
    }
    catch (const HTTP_Exception& e) {
        status = Status(e.code); 
        body = e.msg;
    }
    catch (...) {
        status = Status(Status::INTERNAL_SERVER_ERROR);
        body = "Unknown error";
    }
}
string HttpResponse::extract() {
    /* default headers */
    time_t now = time(nullptr);
    headers["Date"] = ctime(&now);
    if (!body.empty()) {
        headers["Content-Type"] = "text/html";
        headers["Content-Length"] = to_string(body.size() + 2);
    }
    else headers["Content-Length"] = "0";

    string resp = version + ' ' + status.extract() + "\r\n";
    for (auto& h : headers) resp += h.first + ": " + h.second + "\r\n";
    if (!body.empty()) resp += body + "\r\n";
    return resp;
}

/* === handlers === */
void HttpResponse::handleGET()
{
    /* special virtual path → list all pages */
    if (request.path == "records") {
        body = FileUtils::listPages();
        return;
    }

    /* absolute path of the default file */
    std::string base = std::string(FileUtils::ROOT_DIR) + request.path;
    std::string target = base;                    // default fallback

    /* look for query ?lang=he / en / fr */
    auto it = request.query.find("lang");
    if (it != request.query.end())
    {
        const std::string& lang = it->second;     // "he" / "en" / "fr" / …
        size_t dot = base.find_last_of('.');      // before ".html"
        if (dot != std::string::npos)
        {
            std::string candidate = base;
            candidate.insert(dot, "." + lang);    // e.g.  index.en.html
            if (fs::exists(candidate))            // if that variant exists
                target = candidate;               // serve it
        }
    }

    /* read the chosen file (or throw 404 if missing) */
    FileUtils::read(target, body);
}

void HttpResponse::handlePUT() {
    string full = string(FileUtils::ROOT_DIR) + request.path;
    auto q = request.query.find("mode");
    bool append = (q != request.query.end() && q->second == "append");
    FileUtils::write(full, request.body, append);
}
void HttpResponse::handleDELETE() {
    string full = string(FileUtils::ROOT_DIR) + request.path;
    FileUtils::erase(full);
}
