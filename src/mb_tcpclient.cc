/*
 * Copyright (c) 2001 - 2003 Bernd Walter Computer Technology
 * http://www.bwct.de
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the author nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

#include <bwctmb/bwctmb.h>
#include <bwctmb/mbdevice.h>
#include <cstring>
using namespace bwct;

int main(int argc, char *argv[]);
void usage(void);

enum Mode {
	M_UINT16,
	M_INT16,
	M_LFLOAT,
	M_HFLOAT
};

static const char*
mode_name(Mode mode)
{
	switch (mode) {
	case M_UINT16:
		return "uint16";
	case M_INT16:
		return "int16";
	case M_LFLOAT:
		return "lfloat";
	case M_HFLOAT:
		return "hfloat";
	}
	return "";
}

// wrong command line: usage in text mode, an error entry in JSON mode
class UsageError : public Error {
public:
	UsageError(const String& nmsg) : Error(nmsg) {
	}
};

// d0 is the low word, d1 the high word of an IEEE754 single
float
reg_to_f(uint16_t d0, uint16_t d1) {
	uint32_t i = (uint32_t)d1 << 16 | d0;
	float f;
	static_assert(sizeof(f) == sizeof(i), "float must be 32 bit");
	memcpy(&f, &i, sizeof(f));
	return f;
}

void
f_to_reg(float data, uint16_t *d0, uint16_t *d1) {
	uint32_t i;
	memcpy(&i, &data, sizeof(i));
	*d0 = i & 0xffff;
	*d1 = i >> 16;
}

// parse a decimal or hexadecimal (0x...) number and check its range
static long
parse_num(const char* arg, long min, long max, const char* what)
{
	// no automatic base, a leading 0 would mean octal
	const char* digits = (*arg == '-' || *arg == '+') ? arg + 1 : arg;
	const int base = (digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) ? 16 : 10;
	char* end;
	errno = 0;
	long ret = strtol(arg, &end, base);
	if (errno != 0 || end == arg || *end != '\0' || ret < min || ret > max) {
		throw Error(S + "invalid " + what + " '" + arg + "' (allowed " + (int64_t)min + ".." + (int64_t)max + ")");
	}
	return ret;
}

// a float as JSON number with the shortest representation that reads back
// the same float, NaN and Inf have no JSON representation and become null
static JSON
json_float(float f)
{
	JSON ret;
	if (!std::isfinite(f)) {
		ret.set_null();
		return ret;
	}
	char buf[32];
	for (int prec = 6; prec <= 9; prec++) {
		snprintf(buf, sizeof(buf), "%.*G", prec, (double)f);
		if (strtof(buf, NULL) == f) {
			break;
		}
	}
	ret.set_number(String(buf));
	return ret;
}

static JSON
json_int(int64_t val)
{
	JSON ret;
	ret = val;
	return ret;
}

static JSON
json_bool(bool val)
{
	JSON ret;
	ret = val;
	return ret;
}

// values of a write command (value1:value2...) converted by the mode
static SArray<uint16_t>
parse_registers(const String& input, Mode mode, Array<JSON>& jvals)
{
	SArray<uint16_t> vals;
	for (const auto& in : input.split(":")) {
		switch(mode) {
			case M_UINT16:
				{
					// signed values are accepted in both modes
					uint16_t v = (uint16_t)parse_num(in.c_str(), -32768, 65535, "value");
					vals.push_back(v);
					jvals.push_back(json_int(v));
				}
				break;
			case M_INT16:
				{
					int16_t v = (int16_t)parse_num(in.c_str(), -32768, 65535, "value");
					vals.push_back((uint16_t)v);
					jvals.push_back(json_int(v));
				}
				break;
			case M_LFLOAT:
			case M_HFLOAT:
				{
					float x = in.getd();
					uint16_t v[2];
					f_to_reg(x, &v[0], &v[1]);
					if (mode == M_LFLOAT) {
						vals.push_back(v[0]);
						vals.push_back(v[1]);
					} else {
						vals.push_back(v[1]);
						vals.push_back(v[0]);
					}
					jvals.push_back(json_float(x));
				}
				break;
		}
	}
	return vals;
}

// bits as text (1:0:1) and JSON array of booleans
static void
bit_values(const SArray<bool>& vals, String& text, JSON& json)
{
	Array<JSON> jvals;
	for (auto it = vals.begin(); it != vals.end(); ++it) {
		if (it != vals.begin()) {
			text += ":";
		}
		text += *it ? "1" : "0";
		jvals.push_back(json_bool(*it));
	}
	json = std::move(jvals);
}

// registers as text (value1:value2) and JSON array, converted by mode
static void
register_values(const SArray<uint16_t>& vals, Mode mode, String& text, JSON& json)
{
	Array<JSON> jvals;
	char buf[64];
	for (auto it = vals.begin(); it != vals.end(); ++it) {
		if (it != vals.begin()) {
			text += ":";
		}
		switch (mode) {
		case M_UINT16:
			text += (int64_t)*it;
			jvals.push_back(json_int(*it));
			break;
		case M_INT16:
			text += (int64_t)(int16_t)*it;
			jvals.push_back(json_int((int16_t)*it));
			break;
		case M_LFLOAT:
		case M_HFLOAT:
			{
				// a float uses two registers, the count is checked to be even
				auto next = std::next(it);
				if (next == vals.end()) {
					break;
				}
				float x = (mode == M_LFLOAT) ? reg_to_f(*it, *next) : reg_to_f(*next, *it);
				snprintf(buf, sizeof(buf), "%f", x);
				text += buf;
				jvals.push_back(json_float(x));
				it = next;
			}
			break;
		}
	}
	json = std::move(jvals);
}

// single register as text and JSON, float modes are rejected before
static void
register_value(uint16_t val, Mode mode, String& text, JSON& json)
{
	if (mode == M_INT16) {
		text += (int64_t)(int16_t)val;
		json = json_int((int16_t)val);
	} else {
		text += (int64_t)val;
		json = json_int(val);
	}
}

static JSON
json_mbdfu(const Modbus::MbdfuStatus& st)
{
	JSON ret;
	ret = AArray<JSON>();
	ret["version"] = st.version;
	ret["confirmed"] = json_bool(st.confirmed);
	ret["state"] = st.state_text();
	ret["error"] = st.error_text();
	ret["slotsize"] = json_int(st.slotsize);
	return ret;
}

// the library defaults, a scan uses other values for a while
static const int MB_RETRIES = 4;
static const uint16_t MB_TIMEOUT = 2000;
// A gateway reports a missing device after its own timeout, wait long enough
// for that. If there is no answer at all, MB_TIMEOUT is used from then on.
static const uint16_t SCAN_TIMEOUT = 5000;
// highest device address on a serial line, 248-255 are reserved
static const int SCAN_LAST = 247;

// a device found by a scan
struct ScanDevice {
	// vendor, product and version, as far as the device has them
	AArray<String, uint8_t> ident;
	// without identification: the answer of the device, code is the Modbus
	// exception code or 0 for an invalid answer
	int code = 0;
	String message;
};

enum class ScanAnswer {
	none,		// no device
	ok,
	refused		// there is a device, but it doesn't support the request
};

// one request of a scan
template <class F>
static ScanAnswer
scan_request(Modbus& mb, ScanDevice& dev, F request)
{
	for (int ntry = 0;; ntry++) {
		const bool last = ntry >= 2;
		try {
			request();
			return ScanAnswer::ok;
		} catch (Modbus::Error& e) {
			const int code = e.get_errno();
			if (code == 0x0a || code == 0x0b) {
				// from the gateway: path unavailable, device doesn't respond
				return ScanAnswer::none;
			}
			const bool closed = e.msg.find("TCP read failure") != String::npos ||
			    e.msg.find("TCP write failure") != String::npos;
			if (code == 0 && !last) {
				// closed connection or an invalid answer, once more
				continue;
			}
			if (code == 0 && closed) {
				// some gateways do this instead of an answer
				return ScanAnswer::none;
			}
			if (e.msg.find("different sequence in response") != String::npos) {
				// the gateway does this for every address
				throw Error(e.msg + ", try option -i");
			}
			// the message without "MB address@[ip]:port: "
			const String prefix = S + "MB " + e.address + "@[" + e.IP + "]:" + e.Port + ": ";
			dev.code = code;
			dev.message = (e.msg.find(prefix) == 0) ? e.msg.substr(prefix.length()) : e.msg;
			return ScanAnswer::refused;
		} catch (Error& e) {
			if (e.msg == "read timeout") {
				mb.set_timeout(MB_TIMEOUT);
				return ScanAnswer::none;
			}
			const bool closed = e.msg == "socket disconnected" || e.msg == "poll error";
			if (last && closed) {
				return ScanAnswer::none;
			}
			if (last) {
				// no connection, the other addresses would fail as well
				throw;
			}
			if (!closed) {
				// a gateway may need a moment before it accepts the next one
				usleep(500000);
			}
		}
	}
}

// false if there is no device
static bool
scan_address(Modbus& mb, uint8_t address, ScanDevice& dev)
{
	bool legacy = false;
	ScanAnswer answer = scan_request(mb, dev, [&]() {
		dev.ident[0] = mb.identification(address, 0);
	});
	if (answer == ScanAnswer::none) {
		return false;
	}
	if (answer == ScanAnswer::refused) {
		// keep the first answer, the other variants are only an attempt
		ScanDevice tmp;
		answer = scan_request(mb, tmp, [&]() {
			dev.ident[0] = mb.identification_legacy(address, 0);
		});
		legacy = answer == ScanAnswer::ok;
	}
	if (answer != ScanAnswer::ok) {
		// devices with basic conformity don't support single objects
		ScanDevice tmp;
		(void)scan_request(mb, tmp, [&]() {
			dev.ident = mb.identification_stream(address, 1);
		});
		return true;
	}
	// there is a device, so be more patient
	mb.set_retries(MB_RETRIES);
	for (uint8_t num = 1; num <= 2; num++) {
		try {
			dev.ident[num] = legacy ? mb.identification_legacy(address, num) : mb.identification(address, num);
		} catch (Error&) {
			// the device doesn't have it
		}
	}
	mb.set_retries(0);
	return true;
}

// all of stdin, it can only be read once
static String
read_stdin()
{
	std::string content;
	char buf[4096];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
		content.append(buf, n);
	}
	if (ferror(stdin)) {
		throw Error(S + "reading stdin: " + strerror(errno));
	}
	return String(content.c_str());
}

int
main(int argc, char *argv[]) {
	uint8_t address;
	uint16_t number;
	uint16_t val;
	uint16_t count;
	String host;
	String port;
	String cmd;

	Mode mode = M_UINT16;

	bool ignore_sequence = false;
	bool json_output = false;
	// device commands
	String cache_dir = DeviceCache::default_dir();
	bool use_cache = true;
	bool refresh = false;
	std::vector<String> device_dirs;
	JSON dev_cfg;
	dev_cfg = AArray<JSON>();

	int ch;
	// options are only allowed before ip/port, glibc's getopt would
	// otherwise also take "-m" and negative values from the command list
#ifdef __GLIBC__
	const char* optstring = "+c:D:f:ijnr";
#else
	const char* optstring = "c:D:f:ijnr";
#endif
	while ((ch = getopt(argc, argv, optstring)) != -1) {
		switch (ch) {
		case 'c':
			cache_dir = optarg;
			break;
		case 'D':
			try {
				if (!dev_cfg.parse(String(optarg)) || !dev_cfg.is_object()) {
					throw Error("JSON object expected");
				}
			} catch (std::exception& e) {
				fprintf(stderr, "Error: -D: %s\n", e.what());
				exit(1);
			}
			break;
		case 'f':
			device_dirs.push_back(optarg);
			break;
		case 'i':
			ignore_sequence = true;
			break;
		case 'j':
			json_output = true;
			break;
		case 'n':
			use_cache = false;
			break;
		case 'r':
			refresh = true;
			break;
		case '?':
			default:
			usage();
		}
	}
	if (!device_dirs.empty()) {
		try {
			devicefiles_load_dirs(device_dirs);
		} catch (std::exception& e) {
			fprintf(stderr, "Error: %s\n", e.what());
			exit(1);
		}
	}
	argc -= optind - 1;
	argv += optind - 1;

	if (argc < 3)
		usage();
	host = argv[1];
	port = argv[2];
	Modbus mb(host, port);
	mb.set_ignore_sequence(ignore_sequence);
	argc -= 3;
	argv += 3;

	// stdin can only be read once, check it before anything is executed
	int stdin_cmds = 0;
	for (int i = 0; i < argc; i++) {
		if (strcmp(argv[i], "device_write") == 0) {
			stdin_cmds++;
		}
	}
	if (stdin_cmds > 1) {
		fprintf(stderr, "Error: device_write can only be used once, it reads stdin\n");
		exit(1);
	}

	// devices of the device commands, with the saved data of earlier runs
	DeviceCache cache(use_cache ? cache_dir : String());
	std::map<uint8_t, std::unique_ptr<ModbusDevice>> devices;
	auto device = [&](uint8_t addr) -> ModbusDevice& {
		auto& dev = devices[addr];
		if (dev == nullptr) {
			dev.reset(new ModbusDevice(addr, dev_cfg, S + (int)addr + "@[" + host + "]:" + port));
			if (!refresh) {
				cache.load(host, port, *dev);
			}
		}
		dev->identify(mb);
		return *dev;
	};
	// after a firmware update the device has to be identified again
	auto forget_device = [&](uint8_t addr) {
		devices.erase(addr);
		cache.remove(host, port, addr);
	};

	// JSON mode: one entry per command with the request and the result
	// or the error, printed as array at the end
	JSON json_cmds;
	json_cmds = Array<JSON>();
	int64_t json_n = 0;
	int ret = 0;

	while (argc > 0) {
		JSON req;
		req = AArray<JSON>();
		req["host"] = host;
		req["port"] = port;
		JSON result;
		bool has_result = false;
		String text;

		try {
			// a scan has no slave address
			const bool is_scan = strcmp(argv[0], "scan") == 0;
			if (argc < 2 && !is_scan) {
				req["arguments"] = String(argv[0]);
				throw UsageError(S + "incomplete command '" + argv[0] + "'");
			}

			{
				String x;
				x = argv[0];
				if (x == "-m") {
					x = argv[1];
					if (x == "uint16") {
						mode = M_UINT16;
					} else if (x == "int16") {
						mode = M_INT16;
					} else if (x == "lfloat") {
						mode = M_LFLOAT;
					} else if (x == "hfloat") {
						mode = M_HFLOAT;
					} else {
						req["option"] = "-m";
						req["value"] = x;
						throw UsageError(S + "unknown mode '" + x + "'");
					}
					argc -= 2;
					argv += 2;
					continue;
				}
			}

			if (is_scan) {
				address = 0;
				cmd = argv[0];
				req["command"] = cmd;
				argc -= 1;
				argv += 1;
			} else {
				req["address"] = String(argv[0]);
				req["command"] = String(argv[1]);
				address = parse_num(argv[0], 0, 255, "slave address");
				req["address"] = json_int(address);
				cmd = argv[1];
				argc -= 2;
				argv += 2;
			}

			// the arguments of a command, before they are checked
			auto need = [&](int n) {
				if (argc < n) {
					throw UsageError(S + cmd + ": missing arguments");
				}
			};

			if (is_scan) {
				int first = 1;
				int last = SCAN_LAST;
				// an argument with '-' is the range, else it is the next command
				if (argc > 0 && isdigit((unsigned char)argv[0][0]) && strchr(argv[0], '-') != NULL) {
					req["range"] = String(argv[0]);
					Array<String> range = String(argv[0]).split("-", 2);
					first = parse_num(range[0].c_str(), 1, 255, "first address");
					last = parse_num(range[1].c_str(), first, 255, "last address");
					argc -= 1;
					argv += 1;
				}
				req["range"] = S + first + "-" + last;
				Array<JSON> found;
				result = found;
				// also after an error, with the devices found so far
				has_result = true;
				mb.set_retries(0);
				mb.set_timeout(SCAN_TIMEOUT);
				for (int addr = first; addr <= last; addr++) {
					ScanDevice dev;
					if (!scan_address(mb, addr, dev)) {
						continue;
					}
					JSON entry;
					entry = AArray<JSON>();
					entry["address"] = json_int(addr);
					static const char* const names[] = { "vendor", "product", "version" };
					String line;
					for (uint8_t num = 0; num <= 2; num++) {
						const bool have = dev.ident.contains(num);
						if (have) {
							entry[names[num]] = dev.ident[num];
						} else {
							entry[names[num]].set_null();
						}
						line += S + " " + names[num] + "=" + (have ? dev.ident[num] : String("-"));
					}
					if (dev.ident.empty()) {
						JSON error;
						error = AArray<JSON>();
						error["message"] = dev.message;
						error["code"] = json_int(dev.code);
						entry["error"] = error;
						line = S + " no identification: " + dev.message;
						if (dev.code != 0) {
							line += S + " (exception " + dev.code + ")";
						}
					}
					found.push_back(entry);
					result = found;
					if (!json_output) {
						printf("%i@[%s]:%s%s\n", addr, host.c_str(), port.c_str(), line.c_str());
						// a scan takes a while, show it now, also in a pipe
						fflush(stdout);
					}
				}
				mb.set_retries(MB_RETRIES);
				mb.set_timeout(MB_TIMEOUT);
				if (!json_output) {
					printf("[%s]:%s scan %i-%i finished, devices found: %zu\n",
					    host.c_str(), port.c_str(), first, last, found.size());
				}
			} else if (cmd == "scan")  {
				throw Error("scan: use it without slave address: ip port scan [first-last]");
			} else if (cmd == "read_inputs" || cmd == "read_coils")  {
				need(2);
				number = parse_num(argv[0], 0, 65535, "number");
				count = parse_num(argv[1], 1, 65535, "count");
				req["number"] = json_int(number);
				req["count"] = json_int(count);
				bool inputs = (cmd == "read_inputs");
				auto vals = inputs ? mb.read_discrete_inputs(address, number, count) : mb.read_coils(address, number, count);
				bit_values(vals, text, result);
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s %s %i=%s\n",
					    address, host.c_str(), port.c_str(), inputs ? "inputs" : "coils", number, text.c_str());
				}
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_input" || cmd == "read_coil")  {
				need(1);
				number = parse_num(argv[0], 0, 65535, "number");
				req["number"] = json_int(number);
				bool input = (cmd == "read_input");
				auto res = input ? mb.read_discrete_input(address, number) : mb.read_coil(address, number);
				result = json_bool(res);
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s %s %i=%i\n",
					    address, host.c_str(), port.c_str(), input ? "input" : "coil", number, res ? 1 : 0);
				}
				argc -= 1;
				argv += 1;
			} else if (cmd == "write_coils")  {
				need(2);
				number = parse_num(argv[0], 0, 65535, "number");
				req["number"] = json_int(number);
				SArray<bool> vals;
				String input = argv[1];
				Array<JSON> jvals;
				for (const auto& in : input.split(":")) {
					bool v = parse_num(in.c_str(), -32768, 65535, "coil value") != 0;
					vals.push_back(v);
					jvals.push_back(json_bool(v));
				}
				req["values"] = std::move(jvals);
				mb.write_coils(address, number, vals);
				argc -= 2;
				argv += 2;
			} else if (cmd == "write_coil")  {
				need(2);
				number = parse_num(argv[0], 0, 65535, "number");
				val = parse_num(argv[1], 0, 1, "coil value");
				req["number"] = json_int(number);
				req["value"] = json_bool(val);
				mb.write_coil(address, number, val);
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_input_registers" || cmd == "read_holding_registers")  {
				need(2);
				number = parse_num(argv[0], 0, 65535, "number");
				count = parse_num(argv[1], 1, 65535, "count");
				req["number"] = json_int(number);
				req["count"] = json_int(count);
				req["mode"] = mode_name(mode);
				if ((mode == M_LFLOAT || mode == M_HFLOAT) && (count % 2) != 0) {
					throw Error("float mode needs an even register count");
				}
				bool inputs = (cmd == "read_input_registers");
				auto vals = inputs ? mb.read_input_registers(address, number, count) : mb.read_holding_registers(address, number, count);
				register_values(vals, mode, text, result);
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s %s %i=%s\n",
					    address, host.c_str(), port.c_str(), inputs ? "inputs" : "registers", number, text.c_str());
				}
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_input_register" || cmd == "read_holding_register")  {
				need(1);
				number = parse_num(argv[0], 0, 65535, "number");
				req["number"] = json_int(number);
				req["mode"] = mode_name(mode);
				bool input = (cmd == "read_input_register");
				if (mode == M_LFLOAT || mode == M_HFLOAT) {
					throw Error(S + "float mode needs two registers, use " + (input ? "read_input_registers" : "read_holding_registers"));
				}
				auto res = input ? mb.read_input_register(address, number) : mb.read_holding_register(address, number);
				register_value(res, mode, text, result);
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s %s %i=%s\n",
					    address, host.c_str(), port.c_str(), input ? "input" : "register", number, text.c_str());
				}
				argc -= 1;
				argv += 1;
			} else if (cmd == "write_register")  {
				need(2);
				number = parse_num(argv[0], 0, 65535, "number");
				req["number"] = json_int(number);
				req["mode"] = mode_name(mode);
				val = 0;
				switch(mode) {
					case M_UINT16:
						val = (uint16_t)parse_num(argv[1], 0, 65535, "value");
						req["value"] = json_int(val);
						break;
					case M_INT16:
						val = (int16_t)parse_num(argv[1], -32768, 32767, "value");
						req["value"] = json_int((int16_t)val);
						break;
					case M_LFLOAT:
					case M_HFLOAT:
						throw Error("float mode needs two registers, use write_registers");
				}
				mb.write_register(address, number, val);
				argc -= 2;
				argv += 2;
			} else if (cmd == "write_registers")  {
				need(2);
				number = parse_num(argv[0], 0, 65535, "number");
				req["number"] = json_int(number);
				req["mode"] = mode_name(mode);
				Array<JSON> jvals;
				auto vals = parse_registers(argv[1], mode, jvals);
				req["values"] = std::move(jvals);
				mb.write_registers(address, number, vals);
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_file_record")  {
				need(3);
				uint16_t file = parse_num(argv[0], 0, 65535, "file");
				number = parse_num(argv[1], 0, 65535, "record");
				count = parse_num(argv[2], 1, 65535, "count");
				req["file"] = json_int(file);
				req["number"] = json_int(number);
				req["count"] = json_int(count);
				req["mode"] = mode_name(mode);
				if ((mode == M_LFLOAT || mode == M_HFLOAT) && (count % 2) != 0) {
					throw Error("float mode needs an even register count");
				}
				auto vals = mb.read_file_record(address, file, number, count);
				register_values(vals, mode, text, result);
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s file %i record %i=%s\n",
					    address, host.c_str(), port.c_str(), file, number, text.c_str());
				}
				argc -= 3;
				argv += 3;
			} else if (cmd == "write_file_record")  {
				need(3);
				uint16_t file = parse_num(argv[0], 0, 65535, "file");
				number = parse_num(argv[1], 0, 65535, "record");
				req["file"] = json_int(file);
				req["number"] = json_int(number);
				req["mode"] = mode_name(mode);
				Array<JSON> jvals;
				auto vals = parse_registers(argv[2], mode, jvals);
				req["values"] = std::move(jvals);
				mb.write_file_record(address, file, number, vals);
				argc -= 3;
				argv += 3;
			} else if (cmd == "identification")  {
				need(1);
				int strnum = parse_num(argv[0], 0, 255, "string number");
				req["string"] = json_int(strnum);
				bool legacy = false;
				String res = mb.identification_auto(address, strnum, legacy);
				result = res;
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s String %i=%s\n",
					    address, host.c_str(), port.c_str(), strnum, res.c_str());
				}
				argc -= 1;
				argv += 1;
			} else if (cmd == "bwct_set_address")  {
				need(2);
				int newaddress = parse_num(argv[0], 0, 255, "new address");
				req["new_address"] = json_int(newaddress);
				req["serial"] = String(argv[1]);
				mb.bwct_set_address(address, newaddress, String(argv[1]));
				argc -= 2;
				argv += 2;
			} else if (cmd == "bwct_read_magcard")  {
				String res = mb.bwct_read_magcard(address);
				result = res;
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s Cardreader (%s)\n",
					    address, host.c_str(), port.c_str(), res.c_str());
				}
			} else if (cmd == "bwct_fw_update")  {
				need(1);
				req["file"] = String(argv[0]);
				// whatever happens, the saved version may be outdated
				forget_device(address);
				mb.bwct_fw_update(address, argv[0]);
				argc -= 1;
				argv += 1;
			} else if (cmd == "mbdfu_update" || cmd == "mbdfu_test")  {
				need(1);
				req["file"] = String(argv[0]);
				forget_device(address);
				int percent = -1;
				auto progress = [&](size_t done, size_t total) {
					int now = (uint64_t)done * 100 / total;
					if (json_output || now == percent) {
						return;
					}
					percent = now;
					printf("\r%zu/%zu bytes, %i%%", done, total, percent);
					if (done == total) {
						printf(", checking and rebooting\n");
					}
					fflush(stdout);
				};
				Modbus::MbdfuStatus st;
				try {
					st = mb.mbdfu_update(address, argv[0], cmd == "mbdfu_update", progress);
				} catch (...) {
					// finish the progress line before the error message
					if (percent >= 0 && percent < 100) {
						printf("\n");
						fflush(stdout);
					}
					throw;
				}
				result = json_mbdfu(st);
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s firmware version=%s %s\n",
					    address, host.c_str(), port.c_str(), st.version.c_str(),
					    st.confirmed ? "confirmed" : "test run, not confirmed");
				}
				argc -= 1;
				argv += 1;
			} else if (cmd == "diag_counters")  {
				// the counters of function 0x08; devices may support only some
				static const struct {
					uint16_t sub;
					const char* name;
				} counters[] = {
					{ 0x0b, "bus_messages" },
					{ 0x0c, "bus_errors" },
					{ 0x0d, "exceptions" },
					{ 0x0e, "server_messages" },
					{ 0x0f, "no_response" },
					{ 0x10, "nak" },
					{ 0x11, "busy" },
					{ 0x12, "overruns" },
				};
				result = AArray<JSON>();
				bool found = false;
				for (const auto& c : counters) {
					try {
						uint16_t val = mb.diagnostics(address, c.sub);
						result[c.name] = json_int(val);
						found = true;
						if (!json_output) {
							printf("%i@[%s]:%s %s=%u\n", address, host.c_str(), port.c_str(), c.name, val);
						}
					} catch (Modbus::Error& e) {
						// illegal function, address or value: not supported
						if (e.get_errno() < 1 || e.get_errno() > 3) {
							throw;
						}
					}
				}
				if (!found) {
					throw Error("device has no diagnostic counters");
				}
				has_result = true;
			} else if (cmd == "diag_clear")  {
				mb.diagnostics(address, 0x0a);
			} else if (cmd == "mbdfu_status" || cmd == "mbdfu_confirm")  {
				if (cmd == "mbdfu_confirm") {
					mb.mbdfu_confirm(address);
				}
				Modbus::MbdfuStatus st = mb.mbdfu_status(address);
				result = json_mbdfu(st);
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s firmware version=%s %s, state=%s, error=%s, slotsize=%u\n",
					    address, host.c_str(), port.c_str(), st.version.c_str(),
					    st.confirmed ? "confirmed" : "test run, not confirmed",
					    st.state_text().c_str(), st.error_text().c_str(), st.slotsize);
				}
			} else if (cmd == "device_identify")  {
				ModbusDevice& dev = device(address);
				result = AArray<JSON>();
				result["vendor"] = dev.vendor;
				result["product"] = dev.product;
				result["version"] = dev.version;
				if (dev.desc != nullptr) {
					result["device_file"] = dev.desc->filename;
				} else {
					result["device_file"].set_null();
				}
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s vendor=%s product=%s version=%s device_file=%s\n",
					    address, host.c_str(), port.c_str(), dev.vendor.c_str(), dev.product.c_str(),
					    dev.version.c_str(), dev.desc != nullptr ? dev.desc->filename.c_str() : "-");
				}
			} else if (cmd == "device_read")  {
				ModbusDevice& dev = device(address);
				if (dev.desc == nullptr) {
					throw Error(S + "no device file for " + dev.vendor + " " + dev.product);
				}
				result = AArray<JSON>();
				result["vendor"] = dev.vendor;
				result["product"] = dev.product;
				result["version"] = dev.version;
				dev.poll(mb, result);
				has_result = true;
				if (!json_output) {
					printf("%i@[%s]:%s device=%s", address, host.c_str(), port.c_str(), result.generate(true).c_str());
				}
			} else if (cmd == "device_write")  {
				JSON values;
				String input = read_stdin();
				try {
					if (!values.parse(input)) {
						throw Error("no data");
					}
				} catch (std::exception& e) {
					throw Error(S + "device_write: invalid JSON on stdin: " + e.what());
				}
				req["values"] = values;
				ModbusDevice& dev = device(address);
				if (dev.desc == nullptr) {
					throw Error(S + "no device file for " + dev.vendor + " " + dev.product);
				}
				// nothing is written if a name is wrong
				std::vector<String> bad = dev.unwritable(values);
				if (!bad.empty()) {
					String names;
					for (const auto& n : bad) {
						if (!names.empty()) {
							names += ", ";
						}
						names += n;
					}
					throw Error(S + "device_write: unknown or not writable: " + names);
				}
				dev.command(mb, values);
			} else if (cmd == "nothing")  {
				// no operation
			} else {
				throw UsageError(S + "unknown command '" + cmd + "'");
			}

			if (json_output) {
				JSON entry;
				entry = AArray<JSON>();
				entry["request"] = req;
				entry["status"] = "ok";
				if (has_result) {
					entry["result"] = result;
				}
				json_cmds[json_n++] = entry;
			}
		} catch (std::exception& e) {
			if (!json_output) {
				if (dynamic_cast<UsageError*>(&e) != NULL) {
					usage();
				}
				fprintf(stderr, "Error: %s\n", e.what());
				// the following commands are not executed
				ret = 1;
				break;
			}
			// Modbus exception code of the device, 0 for other errors
			// (connection, timeout, invalid answer or arguments)
			int64_t code = 0;
			if (auto* mbe = dynamic_cast<Modbus::Error*>(&e)) {
				code = mbe->get_errno();
			}
			JSON error;
			error = AArray<JSON>();
			error["message"] = String(e.what());
			error["code"] = code;
			JSON entry;
			entry = AArray<JSON>();
			entry["request"] = req;
			entry["status"] = "error";
			entry["error"] = error;
			if (has_result) {
				entry["result"] = result;
			}
			json_cmds[json_n++] = entry;
			// like the text mode the following commands are not executed
			ret = 1;
			break;
		}
	}

	// what was learned about the devices, also after an error
	for (const auto& [addr, dev] : devices) {
		(void)addr;
		try {
			cache.save(host, port, *dev);
		} catch (std::exception& e) {
			fprintf(stderr, "Warning: %s\n", e.what());
		}
	}

	if (json_output) {
		printf("%s", json_cmds.generate(true).c_str());
	}
	return ret;
}

void
usage(void) {

	printf("usage: mb_tcpclient [-ijnr] [-c cachedir] [-D devconfig] [-f devicedir] ip port [-m mode] slaveaddress cmd [cmddata] \n");
	printf("       mb_tcpclient [-ij] ip port scan [first-last]\n");
	printf(" -i ignore the sequence number of answers\n");
	printf(" -j output as JSON: an array with one entry per command, each with\n");
	printf("    the request, \"status\" ok or error and the \"result\" (read commands)\n");
	printf("    or the \"error\" with \"message\" and \"code\" (Modbus exception code,\n");
	printf("    0 for other errors), processing stops at the first error\n");
	printf(" -c directory for the saved device data of the device commands\n");
	printf("    (default $XDG_CACHE_HOME/bwctmb or ~/.cache/bwctmb)\n");
	printf(" -n don't use saved device data\n");
	printf(" -r identify the devices again, replaces the saved data\n");
	printf(" -D device config as JSON object for the device commands, e.g.\n");
	printf("    '{\"device_file\": \"my.json\"}' or '{\"DS18B20\": [{\"register\": 5}]}'\n");
	printf(" -f directory with device files, can be repeated, replaces the defaults\n");
	printf(" scan (without slaveaddress): vendor, product and version of all devices on\n");
	printf("  the bus, also of devices without identification, if they answer with an\n");
	printf("  error; addresses 1-247 or the given range (up to 255)\n");
	printf(" modes: uint16 (default), int16, lfloat, hfloat\n");
	printf(" numbers are decimal or hexadecimal with 0x, e.g. 12800 or 0x3200\n");
	printf(" read_input inputnumber\n");
	printf(" read_inputs inputnumber count\n");
	printf(" read_coil coilnumber\n");
	printf(" read_coils coilnumber count\n");
	printf(" write_coil coilnumber value\n");
	printf(" write_coils coilnumber value1:value2[:value3[...]]\n");
	printf(" read_input_register registernumber\n");
	printf(" read_input_registers registernumber count\n");
	printf(" read_holding_register registernumber\n");
	printf(" read_holding_registers registernumber count\n");
	printf(" write_registers registernumber value1:value2[:value3[...]]\n");
	printf(" write_register registernumber value\n");
	printf(" read_file_record filenumber recordnumber count\n");
	printf(" write_file_record filenumber recordnumber value1[:value2[...]]\n");
	printf(" identification stringnumber (MEI type 0x0e, falls back to 0x0d of older BWCT devices)\n");
	printf("  string 0 vendor\n");
	printf("  string 1 product\n");
	printf("  string 2 version\n");
	printf("  string 3 url\n");
	printf("  string 128 bwct device serial\n");
	printf("  string 129 bwct firmware serial\n");
	printf(" bwct_set_address newaddress serial\n");
	printf(" bwct_read_magcard\n");
	printf(" diag_counters (counters of Modbus function 0x08)\n");
	printf(" diag_clear (clear these counters)\n");
	printf(" bwct_fw_update firmwarefile\n");
	printf(" mbdfu_update imagefile (devices with newer bootloader): update with the\n");
	printf("  signed image, reboot, check the version and confirm the new firmware)\n");
	printf(" mbdfu_test imagefile (the same without confirming, the next reboot reverts)\n");
	printf(" mbdfu_status\n");
	printf(" mbdfu_confirm (confirm the running firmware)\n");
	printf(" device_identify (vendor, product, version and device file)\n");
	printf(" device_read (identifies the device and reads all values of its device file)\n");
	printf(" device_write (writes the JSON object read from stdin, only once per call)\n");
	printf(" nothing\n");
	exit(1);
}
