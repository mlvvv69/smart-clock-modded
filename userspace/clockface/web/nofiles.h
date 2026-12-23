// ThorVG (in LVGL) can load an SVG from a file; libc++ for the browser has no file streams.
// The face never does that: a stream that never opens lets it compile.
#ifndef WEB_NOFILES_H
#define WEB_NOFILES_H
#include <istream>
#include <string>
template <> class std::basic_ifstream<char> : public std::istream {
public:
	basic_ifstream() : std::istream(nullptr) {}
	void open(const std::string &) {}
	bool is_open() const { return false; }
	void close() {}
};
#endif
