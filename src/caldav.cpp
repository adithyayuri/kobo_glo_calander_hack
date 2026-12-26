#include "caldav.h"

#include "ics.h"
#include "timeutil.h"

#include <algorithm>
#include <cstring>

#include <expat.h>

namespace {

std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Element/attribute names arrive with their prefix; compare on the local part.
std::string localName(const char *qname) {
    if (!qname) return "";
    const char *colon = std::strchr(qname, ':');
    return colon ? std::string(colon + 1) : std::string(qname);
}

bool stackHas(const std::vector<std::string> &stack, const char *name) {
    for (const auto &s : stack) {
        if (s == name) return true;
    }
    return false;
}

struct DavItem {
    std::string href;
    std::string displayName;
    std::string calendarData;
    bool isCalendar = false;
    bool supportsVEvent = false;
    bool hasPrivileges = false;
    bool canWrite = false;
};

struct ParseState {
    std::vector<std::string> stack;
    std::string text;
    DavItem cur;
    bool inResponse = false;
    std::vector<DavItem> items;
    std::string principal;
    std::string home;
};

void XMLCALL onStart(void *ud, const XML_Char *name, const XML_Char **attrs) {
    ParseState *st = static_cast<ParseState *>(ud);
    std::string local = localName(name);
    st->stack.push_back(local);
    st->text.clear();

    if (local == "current-user-privilege-set") {
        st->cur.hasPrivileges = true;
    } else if (stackHas(st->stack, "current-user-privilege-set") &&
               (local == "write" || local == "write-content" ||
                local == "bind" || local == "all")) {
        st->cur.canWrite = true;
    }

    if (local == "response") {
        st->cur = DavItem();
        st->inResponse = true;
    } else if (local == "calendar") {
        st->cur.isCalendar = true;
    } else if (local == "comp") {
        for (int i = 0; attrs && attrs[i]; i += 2) {
            if (localName(attrs[i]) == "name" && attrs[i + 1] &&
                std::string(attrs[i + 1]) == "VEVENT") {
                st->cur.supportsVEvent = true;
            }
        }
    }
}

void XMLCALL onChar(void *ud, const XML_Char *s, int len) {
    ParseState *st = static_cast<ParseState *>(ud);
    st->text.append(s, static_cast<size_t>(len));
}

void XMLCALL onEnd(void *ud, const XML_Char *name) {
    ParseState *st = static_cast<ParseState *>(ud);
    std::string local = localName(name);

    bool inPrincipal = stackHas(st->stack, "current-user-principal");
    bool inHome = stackHas(st->stack, "calendar-home-set");

    if (local == "href") {
        std::string v = trim(st->text);
        if (inPrincipal) {
            st->principal = v;
        } else if (inHome) {
            st->home = v;
        } else if (st->inResponse && st->cur.href.empty()) {
            st->cur.href = v;
        }
    } else if (local == "displayname") {
        if (st->inResponse) st->cur.displayName = trim(st->text);
    } else if (local == "calendar-data") {
        if (st->inResponse) st->cur.calendarData = st->text;
    } else if (local == "response") {
        st->items.push_back(st->cur);
        st->inResponse = false;
    }

    if (!st->stack.empty()) st->stack.pop_back();
    st->text.clear();
}

bool parseXml(const std::string &xml, ParseState &st) {
    XML_Parser p = XML_ParserCreate(nullptr);
    if (!p) return false;
    XML_SetUserData(p, &st);
    XML_SetElementHandler(p, onStart, onEnd);
    XML_SetCharacterDataHandler(p, onChar);
    bool ok = XML_Parse(p, xml.data(), static_cast<int>(xml.size()), 1) !=
              XML_STATUS_ERROR;
    XML_ParserFree(p);
    return ok;
}

std::string statusError(long status) {
    if (status == 401 || status == 403) return "iCloud login failed";
    if (status == 404) return "not found";
    return "HTTP " + std::to_string(status);
}

} // namespace

CalDAVClient::CalDAVClient(const Config &config, HttpClient &http)
    : config_(config), http_(http) {}

bool CalDAVClient::propfind(const std::string &url, int depth,
                            const std::string &body, std::string &response,
                            std::string &err) {
    std::vector<HttpHeader> headers;
    headers.push_back({"Depth", depth == 0 ? "0" : "1"});
    headers.push_back({"Content-Type", "application/xml; charset=utf-8"});

    HttpResponse resp = http_.request("PROPFIND", url, body, headers);
    if (!resp.error.empty()) {
        err = resp.error;
        return false;
    }
    if (resp.status != 207 && resp.status != 200) {
        err = statusError(resp.status);
        return false;
    }
    response = resp.body;
    return true;
}

bool CalDAVClient::discover(std::vector<CalendarInfo> &out, std::string &err) {
    out.clear();
    err.clear();

    if (!config_.calendarSet()) {
        err = "Set iCloud login in config.yaml";
        return false;
    }

    // 1. current-user-principal
    const std::string root = "https://caldav.icloud.com/";
    const std::string principalBody =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<D:propfind xmlns:D=\"DAV:\">\n"
        "  <D:prop><D:current-user-principal/></D:prop>\n"
        "</D:propfind>\n";

    std::string xml;
    if (!propfind(root, 0, principalBody, xml, err)) return false;

    ParseState st;
    if (!parseXml(xml, st)) {
        err = "bad principal XML";
        return false;
    }
    if (st.principal.empty()) {
        err = "no current-user-principal";
        return false;
    }
    std::string principalUrl = HttpClient::resolveUrl(root, st.principal);

    // 2. calendar-home-set
    const std::string homeBody =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<D:propfind xmlns:D=\"DAV:\" "
        "xmlns:C=\"urn:ietf:params:xml:ns:caldav\">\n"
        "  <D:prop><C:calendar-home-set/></D:prop>\n"
        "</D:propfind>\n";

    xml.clear();
    if (!propfind(principalUrl, 0, homeBody, xml, err)) return false;

    ParseState st2;
    if (!parseXml(xml, st2)) {
        err = "bad home XML";
        return false;
    }
    if (st2.home.empty()) {
        err = "no calendar-home-set";
        return false;
    }
    std::string homeUrl = HttpClient::resolveUrl(principalUrl, st2.home);

    // 3. collections
    const std::string listBody =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<D:propfind xmlns:D=\"DAV:\" "
        "xmlns:C=\"urn:ietf:params:xml:ns:caldav\">\n"
        "  <D:prop>\n"
        "    <D:displayname/>\n"
        "    <D:resourcetype/>\n"
        "    <D:current-user-privilege-set/>\n"
        "    <C:supported-calendar-component-set/>\n"
        "  </D:prop>\n"
        "</D:propfind>\n";

    xml.clear();
    if (!propfind(homeUrl, 1, listBody, xml, err)) return false;

    ParseState st3;
    if (!parseXml(xml, st3)) {
        err = "bad calendar list XML";
        return false;
    }

    std::vector<CalendarInfo> all;
    for (const auto &item : st3.items) {
        if (!item.isCalendar || !item.supportsVEvent) continue;
        if (item.href.empty()) continue;
        CalendarInfo info;
        info.displayName = item.displayName.empty() ? item.href : item.displayName;
        info.url = HttpClient::resolveUrl(homeUrl, item.href);
        info.writable = !item.hasPrivileges || item.canWrite;
        all.push_back(info);
    }

    if (all.empty()) {
        err = "no event calendars found";
        return false;
    }

    // Keep configured display names; an empty list means every calendar.
    if (config_.icloud.calendars.empty()) {
        out = all;
        return true;
    }

    std::string missing;
    for (const auto &want : config_.icloud.calendars) {
        bool found = false;
        for (const auto &c : all) {
            if (c.displayName == want) {
                out.push_back(c);
                found = true;
            }
        }
        if (!found) {
            if (!missing.empty()) missing += ", ";
            missing += want;
        }
    }
    if (out.empty()) {
        err = "Calendar not found: " + missing;
        return false;
    }
    if (!missing.empty()) err = "Calendar not found: " + missing;
    return true;
}

bool CalDAVClient::fetchEvents(const std::string &calendarUrl, time_t from,
                               time_t to, std::vector<Event> &out,
                               std::string &err) {
    std::string rangeStart = formatICalUTC(from);
    std::string rangeEnd = formatICalUTC(to);

    std::string body =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<C:calendar-query xmlns:D=\"DAV:\" "
        "xmlns:C=\"urn:ietf:params:xml:ns:caldav\">\n"
        "  <D:prop>\n"
        "    <D:getetag/>\n"
        "    <C:calendar-data/>\n"
        "  </D:prop>\n"
        "  <C:filter>\n"
        "    <C:comp-filter name=\"VCALENDAR\">\n"
        "      <C:comp-filter name=\"VEVENT\">\n"
        "        <C:time-range start=\"" +
        rangeStart + "\" end=\"" + rangeEnd +
        "\"/>\n"
        "      </C:comp-filter>\n"
        "    </C:comp-filter>\n"
        "  </C:filter>\n"
        "</C:calendar-query>\n";

    std::vector<HttpHeader> headers;
    headers.push_back({"Depth", "1"});
    headers.push_back({"Content-Type", "application/xml; charset=utf-8"});

    HttpResponse resp = http_.request("REPORT", calendarUrl, body, headers);
    if (!resp.error.empty()) {
        err = resp.error;
        return false;
    }
    if (resp.status != 207 && resp.status != 200) {
        err = statusError(resp.status);
        return false;
    }

    ParseState st;
    if (!parseXml(resp.body, st)) {
        err = "bad calendar-data XML";
        return false;
    }

    bool any = false;
    for (const auto &item : st.items) {
        if (item.calendarData.empty()) continue;
        std::vector<Event> parsed = parseICS(item.calendarData, from, to);
        out.insert(out.end(), parsed.begin(), parsed.end());
        any = true;
    }

    // Zero events is a valid result.
    (void)any;
    return true;
}

namespace {

// Escape special characters in iCalendar text
std::string escapeICal(const std::string &s) {
    std::string out;
    out.reserve(s.size() + 10);
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == ';') out += "\\;";
        else if (c == ',') out += "\\,";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "";
        else out += c;
    }
    return out;
}

// Generate a UUID-like string for UID
std::string generateUID() {
    static const char *chars = "0123456789abcdef";
    std::string uid;
    uid.reserve(36);
    // Simple pseudo-random UID (not cryptographically secure, but unique enough)
    for (int i = 0; i < 32; ++i) {
        uid += chars[rand() % 16];
    }
    // Format as UUID: 8-4-4-4-12
    std::string uuid;
    uuid = uid.substr(0, 8) + "-" + uid.substr(8, 4) + "-4" + uid.substr(12, 3) + "-";
    uuid += chars[(rand() % 4) + 8]; // variant bits
    uuid += uid.substr(15, 3) + "-" + uid.substr(18, 12);
    return uuid;
}

// Build iCalendar content for a single event
std::string buildICal(const Event &event, const std::string &uid) {
    std::string ics;
    ics += "BEGIN:VCALENDAR\r\n";
    ics += "VERSION:2.0\r\n";
    ics += "PRODID:-//kobocal//NONSGML kobocal//EN\r\n";
    ics += "CALSCALE:GREGORIAN\r\n";
    ics += "BEGIN:VEVENT\r\n";
    ics += "UID:" + uid + "\r\n";
    ics += "DTSTAMP:" + formatICalUTC(time(nullptr)) + "\r\n";

    if (event.allDay) {
        // For all-day events, DTEND is exclusive (the day after the last day)
        time_t endExclusive = event.end;
        struct tm tmEnd;
        gmtime_r(&endExclusive, &tmEnd);
        tmEnd.tm_mday += 1;
        endExclusive = timegm(&tmEnd);
        ics += "DTSTART;VALUE=DATE:" + formatICalDate(event.start) + "\r\n";
        ics += "DTEND;VALUE=DATE:" + formatICalDate(endExclusive) + "\r\n";
    } else {
        ics += "DTSTART:" + formatICalUTC(event.start) + "\r\n";
        ics += "DTEND:" + formatICalUTC(event.end) + "\r\n";
    }

    ics += "SUMMARY:" + escapeICal(event.summary) + "\r\n";
    if (!event.location.empty()) {
        ics += "LOCATION:" + escapeICal(event.location) + "\r\n";
    }

    // Add VALARM for alerts (iCloud supports up to 2)
    if (event.alert1 >= 0) {
        ics += "BEGIN:VALARM\r\n";
        ics += "ACTION:DISPLAY\r\n";
        ics += "DESCRIPTION:Reminder\r\n";
        ics += "TRIGGER:-PT" + std::to_string(event.alert1) + "M\r\n";
        ics += "END:VALARM\r\n";
    }
    if (event.alert2 >= 0) {
        ics += "BEGIN:VALARM\r\n";
        ics += "ACTION:DISPLAY\r\n";
        ics += "DESCRIPTION:Reminder\r\n";
        ics += "TRIGGER:-PT" + std::to_string(event.alert2) + "M\r\n";
        ics += "END:VALARM\r\n";
    }

    ics += "END:VEVENT\r\n";
    ics += "END:VCALENDAR\r\n";
    return ics;
}

} // namespace

bool CalDAVClient::createEvent(const std::string &calendarUrl, const Event &event,
                               std::string &uidOut, std::string &err) {
    // A caller-supplied UID makes a retry safe (no duplicate events)
    uidOut = event.uid.empty() ? generateUID() : event.uid;

    // Build iCalendar content
    std::string ics = buildICal(event, uidOut);

    // PUT the event to the calendar URL with the UID as the resource name
    std::string eventUrl = calendarUrl;
    if (eventUrl.back() != '/') eventUrl += '/';
    eventUrl += uidOut + ".ics";

    std::vector<HttpHeader> headers;
    headers.push_back({"Content-Type", "text/calendar; charset=utf-8"});
    headers.push_back({"If-None-Match", "*"}); // Only create if doesn't exist

    HttpResponse resp = http_.request("PUT", eventUrl, ics, headers);
    if (!resp.error.empty()) {
        err = resp.error;
        return false;
    }
    if (resp.status == 412 && !event.uid.empty()) return true; // already saved
    if (resp.status != 201 && resp.status != 200 && resp.status != 204) {
        err = resp.status == 401 ? "iCloud login failed"
              : resp.status == 403 ? "This calendar is view-only"
                                   : statusError(resp.status);
        return false;
    }
    return true;
}
