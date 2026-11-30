/*
 #
 #  File        : gmic_faves.cpp
 #
 #  Description : G'MIC-Qt's faves (see gmic_faves.h), with a minimal JSON reader
 #
 #  Licenses    : CeCILL-C or CeCILL v2.0, as gmic_parser.cpp
 #
*/

#include "gmic_faves.h"

#include <climits>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gmic_string.h"

namespace gmic_ofx {

namespace {

// A JSON value (RFC 8259), only as much as the faves need
struct JsonValue {
	enum class Type { Null, Bool, Number, String, Array, Object };
	Type type = Type::Null;
	double number = 0.;
	std::string string;
	std::vector<JsonValue> array;
	std::vector<std::pair<std::string, JsonValue>> object; // in file order

	// the member of an object named key (the last one if several, as QJsonObject), or null
	const JsonValue* member(const std::string& key) const
	{
		const JsonValue* found = nullptr;
		for (const auto& m : object) {
			if (m.first == key) found = &m.second;
		}
		return found;
	}
};

// A recursive-descent reader of a whole JSON text (RFC 8259): one value, blanks around it
class JsonReader {
public:
	explicit JsonReader(const std::string& text) : _text(text) {}
	// (it refers to the text: C++ Core Guidelines C.12)
	JsonReader(const JsonReader&) = delete;
	JsonReader& operator=(const JsonReader&) = delete;

	// the value of the text, or nothing, with error() saying why
	std::optional<JsonValue> read()
	{
		JsonValue v;
		skipBlanks();
		if (!value(v, 0)) return std::nullopt;
		skipBlanks();
		if (_pos != _text.size()) return fail("garbage after the value");
		return v;
	}

	const std::string& error() const { return _error; }

private:
	static constexpr int kMaxDepth = 256; // (no stack overflow on a crafted file)

	std::nullopt_t fail(const char* what)
	{
		if (_error.empty()) _error = std::string(what) + " at byte " + std::to_string(_pos);
		return std::nullopt;
	}

	bool failed(const char* what)
	{
		fail(what);
		return false;
	}

	void skipBlanks()
	{
		while (_pos < _text.size() && (_text[_pos] == ' ' || _text[_pos] == '\t' || _text[_pos] == '\n' || _text[_pos] == '\r')) ++_pos;
	}

	bool consume(char c)
	{
		skipBlanks();
		if (_pos < _text.size() && _text[_pos] == c) {
			++_pos;
			return true;
		}
		return false;
	}

	bool literal(const char* word)
	{
		const std::string w(word);
		if (_text.compare(_pos, w.size(), w) != 0) return failed("invalid value");
		_pos += w.size();
		return true;
	}

	bool value(JsonValue& v, int depth)
	{
		if (depth > kMaxDepth) return failed("too deeply nested");
		skipBlanks();
		if (_pos >= _text.size()) return failed("unexpected end");
		const char c = _text[_pos];
		switch (c) {
		case '{': return object(v, depth);
		case '[': return array(v, depth);
		case '"':
			v.type = JsonValue::Type::String;
			return string(v.string);
		case 't':
			v.type = JsonValue::Type::Bool;
			return literal("true");
		case 'f':
			v.type = JsonValue::Type::Bool;
			return literal("false");
		case 'n':
			v.type = JsonValue::Type::Null;
			return literal("null");
		default:
			v.type = JsonValue::Type::Number;
			return number(v.number);
		}
	}

	bool object(JsonValue& v, int depth)
	{
		v.type = JsonValue::Type::Object;
		++_pos; // '{'
		if (consume('}')) return true;
		do {
			skipBlanks();
			std::string key;
			if (_pos >= _text.size() || _text[_pos] != '"') return failed("a member name was expected");
			if (!string(key)) return false;
			if (!consume(':')) return failed("':' was expected");
			JsonValue member;
			if (!value(member, depth + 1)) return false;
			v.object.emplace_back(std::move(key), std::move(member));
		} while (consume(','));
		if (!consume('}')) return failed("',' or '}' was expected");
		return true;
	}

	bool array(JsonValue& v, int depth)
	{
		v.type = JsonValue::Type::Array;
		++_pos; // '['
		if (consume(']')) return true;
		do {
			JsonValue element;
			if (!value(element, depth + 1)) return false;
			v.array.push_back(std::move(element));
		} while (consume(','));
		if (!consume(']')) return failed("',' or ']' was expected");
		return true;
	}

	// the 4 hexadecimal digits of a \u escape
	std::optional<unsigned long> hex4()
	{
		if (_text.size() - _pos < 4) return fail("a \\u escape needs 4 hexadecimal digits");
		unsigned long cp = 0;
		for (int k = 0; k < 4; ++k) {
			const char h = _text[_pos++];
			cp <<= 4;
			if (h >= '0' && h <= '9') cp |= (unsigned long)(h - '0');
			else if (h >= 'a' && h <= 'f') cp |= (unsigned long)(h - 'a' + 10);
			else if (h >= 'A' && h <= 'F') cp |= (unsigned long)(h - 'A' + 10);
			else return fail("a \\u escape needs 4 hexadecimal digits");
		}
		return cp;
	}

	// a string, in UTF-8 (its bytes are kept as they are; an unpaired surrogate escape gives U+FFFD,
	// as Qt)
	bool string(std::string& out)
	{
		++_pos; // '"'
		for (;;) {
			if (_pos >= _text.size()) return failed("unterminated string");
			const char c = _text[_pos++];
			if (c == '"') return true;
			if ((unsigned char)c < 0x20) return failed("control character in a string");
			if (c != '\\') {
				out += c;
				continue;
			}
			if (_pos >= _text.size()) return failed("unterminated string");
			const char e = _text[_pos++];
			switch (e) {
			case '"': out += '"'; break;
			case '\\': out += '\\'; break;
			case '/': out += '/'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'n': out += '\n'; break;
			case 'r': out += '\r'; break;
			case 't': out += '\t'; break;
			case 'u': {
				const std::optional<unsigned long> u = hex4();
				if (!u) return false;
				unsigned long cp = *u;
				if (cp >= 0xD800 && cp <= 0xDBFF && _text.compare(_pos, 2, "\\u") == 0) {
					const size_t back = _pos;
					_pos += 2;
					const std::optional<unsigned long> low = hex4();
					if (!low) return false;
					if (*low >= 0xDC00 && *low <= 0xDFFF) {
						cp = 0x10000 + ((cp - 0xD800) << 10) + (*low - 0xDC00);
					} else {
						_pos = back; // (the next escape is read on its own)
					}
				}
				if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD; // unpaired
				appendUtf8(out, cp);
			} break;
			default:
				return failed("invalid escape in a string");
			}
		}
	}

	// a number (RFC 8259's syntax: no '+', no leading zeros, no "inf" or "nan")
	bool number(double& out)
	{
		const size_t start = _pos;
		const auto digits = [this] {
			const size_t from = _pos;
			while (_pos < _text.size() && _text[_pos] >= '0' && _text[_pos] <= '9') ++_pos;
			return _pos > from;
		};
		if (_pos < _text.size() && _text[_pos] == '-') ++_pos;
		if (_pos < _text.size() && _text[_pos] == '0') {
			++_pos;
		} else if (!digits()) {
			return failed("invalid value");
		}
		if (_pos < _text.size() && _text[_pos] == '.') {
			++_pos;
			if (!digits()) return failed("invalid number");
		}
		if (_pos < _text.size() && (_text[_pos] == 'e' || _text[_pos] == 'E')) {
			++_pos;
			if (_pos < _text.size() && (_text[_pos] == '+' || _text[_pos] == '-')) ++_pos;
			if (!digits()) return failed("invalid number");
		}
		// (parseDecimal: no locale; an overflow gives nothing, which Qt reads as a double too)
		const std::optional<double> v = parseDecimal(std::string_view(_text).substr(start, _pos - start), DecimalSyntax::SignedDecimal);
		out = v.value_or(0.);
		return true;
	}

	const std::string& _text;
	size_t _pos = 0;
	std::string _error;
};

// QJsonValue::toString(): the string, empty for another type
std::string toString(const JsonValue* v)
{
	return (v && v->type == JsonValue::Type::String) ? v->string : std::string();
}

// QJsonValue::toInt(): an integer number within int's range, else 0
int toInt(const JsonValue* v)
{
	if (!v || v->type != JsonValue::Type::Number) return 0;
	const double d = v->number;
	return (d == std::floor(d) && d >= (double)INT_MIN && d <= (double)INT_MAX) ? (int)d : 0;
}

// QJsonValue::toArray(): the elements of an array, none for another type
const std::vector<JsonValue>& toArray(const JsonValue* v)
{
	static const std::vector<JsonValue> kNone;
	return (v && v->type == JsonValue::Type::Array) ? v->array : kNone;
}

} // namespace

std::vector<Fave> parseFaves(const std::string& text, std::string& error)
{
	error.clear();
	std::vector<Fave> faves;
	// (FavesModelReader.cpp's MaxFavesFileSize)
	constexpr size_t kMaxFavesFileSize = size_t(64) << 20;
	if (text.size() > kMaxFavesFileSize) {
		error = "too large to be a faves file";
		return faves;
	}
	// a UTF-8 byte-order mark, which QJsonDocument::fromJson() skips
	const std::string_view kBom = "\xEF\xBB\xBF";
	const std::string body = text.compare(0, kBom.size(), kBom) == 0 ? text.substr(kBom.size()) : text;
	JsonReader reader(body);
	const std::optional<JsonValue> document = reader.read();
	if (!document) {
		error = "parse error: " + reader.error();
		return faves;
	}
	if (document->type != JsonValue::Type::Array) {
		error = "a JSON array was expected";
		return faves;
	}
	for (const JsonValue& entry : document->array) {
		if (entry.type != JsonValue::Type::Object) continue;
		Fave fave;
		fave.name = toString(entry.member("Name"));
		fave.originalName = toString(entry.member("originalName"));
		fave.command = toString(entry.member("command"));
		fave.previewCommand = toString(entry.member("preview"));
		if (fave.name.empty() || fave.command.empty()) continue;
		for (const JsonValue& v : toArray(entry.member("defaultParameters"))) {
			fave.values.push_back(toString(&v));
		}
		for (const JsonValue& v : toArray(entry.member("defaultVisibilities"))) {
			fave.visibilities.push_back(toInt(&v));
		}
		faves.push_back(std::move(fave));
	}
	return faves;
}

}
