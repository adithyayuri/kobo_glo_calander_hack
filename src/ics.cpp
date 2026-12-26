#include "ics.h"

#include "timeutil.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

#include <libical/ical.h>

namespace {

const int kMaxInstances = 2000;
const long kMaxIterations = 100000;
const size_t kMaxSummary = 200;

struct Raw {
    std::string uid;
    std::string summary;
    std::string location;
    struct icaltimetype dtstart;
    struct icaltimetype dtend;
    bool hasEnd = false;
    long durationSec = -1;
    bool allDay = false;
    bool cancelled = false;
    bool hasRrule = false;
    struct icalrecurrencetype rrule;
    std::vector<struct icaltimetype> rdates;
    std::vector<struct icaltimetype> exdates;
    bool hasRecurId = false;
    struct icaltimetype recurId;
};

time_t toTimeT(const struct icaltimetype &t) {
    if (icaltime_is_date(t)) {
        int64_t days = daysFromCivil(t.year, static_cast<unsigned>(t.month),
                                     static_cast<unsigned>(t.day));
        return localMidnightUtc(days);
    }
    if (t.zone != nullptr) {
        return icaltime_as_timet_with_zone(t, icaltimezone_get_utc_timezone());
    }
    // Floating times are in the display zone; UTC times are already UTC.
    return icaltime_as_timet(t);
}

std::string clip(const char *s) {
    if (!s) return std::string();
    std::string out(s);
    if (out.size() > kMaxSummary) out.resize(kMaxSummary);
    return out;
}

} // namespace

std::vector<Event> parseICS(const std::string &ics, time_t windowStart,
                            time_t windowEnd) {
    std::vector<Event> result;
    if (ics.empty()) return result;

    icalcomponent *root = icalparser_parse_string(ics.c_str());
    if (!root) return result;

    std::vector<Raw> raws;
    for (icalcomponent *c = icalcomponent_get_first_component(
             root, ICAL_VEVENT_COMPONENT);
         c != nullptr; c = icalcomponent_get_next_component(
                           root, ICAL_VEVENT_COMPONENT)) {
        Raw r;
        std::memset(&r.rrule, 0, sizeof(r.rrule));

        const char *uid = icalcomponent_get_uid(c);
        if (uid) r.uid = uid;

        const char *summary = icalcomponent_get_summary(c);
        r.summary = summary ? clip(summary) : "(busy)";

        const char *location = icalcomponent_get_location(c);
        if (location) r.location = clip(location);

        icalproperty *p =
            icalcomponent_get_first_property(c, ICAL_STATUS_PROPERTY);
        if (p) {
            const char *sv = icalproperty_get_value_as_string(p);
            if (sv && std::strcmp(sv, "CANCELLED") == 0) r.cancelled = true;
        }

        p = icalcomponent_get_first_property(c, ICAL_DTSTART_PROPERTY);
        if (!p) continue; // an event without a start is unusable
        r.dtstart = icalproperty_get_dtstart(p);
        r.allDay = icaltime_is_date(r.dtstart) != 0;

        p = icalcomponent_get_first_property(c, ICAL_DTEND_PROPERTY);
        if (p) {
            r.dtend = icalproperty_get_dtend(p);
            r.hasEnd = true;
        } else {
            p = icalcomponent_get_first_property(c, ICAL_DURATION_PROPERTY);
            if (p) {
                struct icaldurationtype d = icalproperty_get_duration(p);
                r.durationSec = static_cast<long>(icaldurationtype_as_int(d));
            }
        }

        p = icalcomponent_get_first_property(c, ICAL_RRULE_PROPERTY);
        if (p) {
            r.rrule = icalproperty_get_rrule(p);
            r.hasRrule = true;
        }

        for (icalproperty *q =
                 icalcomponent_get_first_property(c, ICAL_RDATE_PROPERTY);
             q != nullptr;
             q = icalcomponent_get_next_property(c, ICAL_RDATE_PROPERTY)) {
            struct icaldatetimeperiodtype dtp = icalproperty_get_rdate(q);
            if (!icaltime_is_null_time(dtp.time)) r.rdates.push_back(dtp.time);
        }

        for (icalproperty *q =
                 icalcomponent_get_first_property(c, ICAL_EXDATE_PROPERTY);
             q != nullptr;
             q = icalcomponent_get_next_property(c, ICAL_EXDATE_PROPERTY)) {
            r.exdates.push_back(icalproperty_get_exdate(q));
        }

        p = icalcomponent_get_first_property(c, ICAL_RECURRENCEID_PROPERTY);
        if (p) {
            r.recurId = icalproperty_get_recurrenceid(p);
            r.hasRecurId = true;
        }

        raws.push_back(r);
    }
    icalcomponent_free(root);

    // Group by UID: one master plus any RECURRENCE-ID overrides.
    std::map<std::string, std::vector<Raw>> groups;
    for (const auto &r : raws) groups[r.uid].push_back(r);

    for (const auto &kv : groups) {
        const std::vector<Raw> &group = kv.second;

        const Raw *master = nullptr;
        for (const auto &r : group) {
            if (!r.hasRecurId) {
                master = &r;
                break;
            }
        }
        if (!master) master = &group.front();

        if (master->cancelled) continue;

        // Overrides keyed by the instance they replace.
        std::map<time_t, const Raw *> overrides;
        for (const auto &r : group) {
            if (r.hasRecurId) overrides[toTimeT(r.recurId)] = &r;
        }

        time_t baseStart = toTimeT(master->dtstart);
        time_t baseEnd;
        if (master->hasEnd) {
            baseEnd = toTimeT(master->dtend);
        } else if (master->durationSec >= 0) {
            baseEnd = baseStart + master->durationSec;
        } else {
            baseEnd = baseStart + (master->allDay ? 86400 : 0);
        }
        if (baseEnd < baseStart) baseEnd = baseStart;
        long duration = static_cast<long>(baseEnd - baseStart);

        std::vector<time_t> starts;
        starts.push_back(baseStart);

        if (master->hasRrule) {
            icalrecur_iterator *it =
                icalrecur_iterator_new(master->rrule, master->dtstart);
            if (it) {
                for (long i = 0; i < kMaxIterations; ++i) {
                    struct icaltimetype t = icalrecur_iterator_next(it);
                    if (icaltime_is_null_time(t)) break;
                    time_t s = toTimeT(t);
                    if (s > windowEnd) break;
                    if (s >= windowStart - 31 * 86400) starts.push_back(s);
                }
                icalrecur_iterator_free(it);
            }
        }

        for (const auto &rd : master->rdates) starts.push_back(toTimeT(rd));

        std::set<time_t> excluded;
        for (const auto &ex : master->exdates) excluded.insert(toTimeT(ex));

        std::sort(starts.begin(), starts.end());
        starts.erase(std::unique(starts.begin(), starts.end()), starts.end());

        std::set<time_t> used;
        for (time_t s : starts) {
            if (excluded.count(s)) continue;

            Event e;
            e.uid = master->uid;
            e.summary = master->summary;
            e.location = master->location;
            e.allDay = master->allDay;

            auto ov = overrides.find(s);
            if (ov != overrides.end()) {
                const Raw *o = ov->second;
                if (o->cancelled) {
                    used.insert(s);
                    continue;
                }
                e.summary = o->summary;
                e.location = o->location;
                e.allDay = o->allDay;
                e.start = toTimeT(o->dtstart);
                if (o->hasEnd) {
                    e.end = toTimeT(o->dtend);
                } else if (o->durationSec >= 0) {
                    e.end = e.start + o->durationSec;
                } else {
                    e.end = e.start + duration;
                }
                used.insert(s);
            } else {
                e.start = s;
                e.end = s + duration;
            }

            if (e.overlaps(windowStart, windowEnd)) result.push_back(e);
            if (static_cast<int>(result.size()) >= kMaxInstances) break;
        }

        // Overrides that moved an instance outside the generated set.
        for (const auto &ov : overrides) {
            if (used.count(ov.first)) continue;
            const Raw *o = ov.second;
            if (o->cancelled) continue;
            Event e;
            e.uid = o->uid;
            e.summary = o->summary;
            e.location = o->location;
            e.allDay = o->allDay;
            e.start = toTimeT(o->dtstart);
            if (o->hasEnd) {
                e.end = toTimeT(o->dtend);
            } else if (o->durationSec >= 0) {
                e.end = e.start + o->durationSec;
            } else {
                e.end = e.start + duration;
            }
            if (e.overlaps(windowStart, windowEnd)) result.push_back(e);
            if (static_cast<int>(result.size()) >= kMaxInstances) break;
        }

        if (static_cast<int>(result.size()) >= kMaxInstances) break;
    }

    // All-day first, then by start time (spec section 6).
    std::sort(result.begin(), result.end(), [](const Event &a, const Event &b) {
        if (a.allDay != b.allDay) return a.allDay;
        if (a.start != b.start) return a.start < b.start;
        return a.summary < b.summary;
    });

    return result;
}
