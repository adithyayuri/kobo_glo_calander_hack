#ifndef CALDAV_H
#define CALDAV_H

#include "config.h"
#include "event.h"
#include "http.h"

#include <ctime>
#include <string>
#include <vector>

struct CalendarInfo {
    std::string displayName;
    std::string url;
    bool writable = true; // false for view-only shares
};

// Read-only iCloud CalDAV client. Discovery follows the standard chain:
 // current-user-principal -> calendar-home-set -> collections.
 // Also supports creating new events via PUT.
 class CalDAVClient {
 public:
     CalDAVClient(const Config &config, HttpClient &http);

     bool discover(std::vector<CalendarInfo> &out, std::string &err);

     bool fetchEvents(const std::string &calendarUrl, time_t from, time_t to,
                      std::vector<Event> &out, std::string &err);

     // Create a new event in the specified calendar.
     // Returns the assigned UID on success.
     bool createEvent(const std::string &calendarUrl, const Event &event,
                      std::string &uidOut, std::string &err);

 private:
     bool propfind(const std::string &url, int depth, const std::string &body,
                   std::string &response, std::string &err);

     const Config &config_;
     HttpClient &http_;
 };

#endif // CALDAV_H
