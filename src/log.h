#ifndef LOG_H
#define LOG_H

#include <string>

// Small rotating log file (<root>/kobocal.log, rotate at 512 KB, one old
// copy). Never log passwords or event titles (spec section 12).
void logInit(const std::string &path);
void logMsg(const char *fmt, ...);

#endif // LOG_H
