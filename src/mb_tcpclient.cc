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
using namespace bwct;

int main(int argc, char *argv[]);
void usage(void);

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

// parse a number and check its range, exits on error
static long
parse_num(const char* arg, long min, long max, const char* what)
{
	char* end;
	errno = 0;
	long ret = strtol(arg, &end, 10);
	if (errno != 0 || end == arg || *end != '\0' || ret < min || ret > max) {
		fprintf(stderr, "Error: invalid %s '%s' (allowed %ld..%ld)\n", what, arg, min, max);
		exit(1);
	}
	return ret;
}

// Read Device Identification: devices following the Modbus specification use
// MEI type 0x0e, older BWCT devices 0x0d, both answer a type they do not know
// with a Modbus exception, so the standard variant is tried first
static String
identification(Modbus& mb, uint8_t address, uint8_t num)
{
	String firstmsg;
	try {
		return mb.identification(address, num);
	} catch (Modbus::Error& e) {
		if (e.get_errno() == 0) {
			// no exception response (timeout, broken answer): no retry
			throw;
		}
		firstmsg = e.what();
	}
	try {
		return mb.identification_legacy(address, num);
	} catch (Modbus::Error& e) {
		if (e.get_errno() == 0) {
			throw;
		}
		throw Error(S + firstmsg + ", legacy variant: " + e.what());
	}
}

int
main(int argc, char *argv[]) {
	uint8_t address;
	uint16_t number;
	uint16_t val;
	uint16_t count;
	int i;
	String host;
	String port;
	String cmd;

	enum {
		M_UINT16,
		M_INT16,
		M_LFLOAT,
		M_HFLOAT
	} mode;

	mode = M_UINT16;

	bool ignore_sequence = false;

	int ch;
	// options are only allowed before ip/port, glibc's getopt would
	// otherwise also take "-m" and negative values from the command list
#ifdef __GLIBC__
	const char* optstring = "+i";
#else
	const char* optstring = "i";
#endif
	while ((ch = getopt(argc, argv, optstring)) != -1) {
		switch (ch) {
		case 'i':
			ignore_sequence = true;
			break;
		case '?':
			default:
			usage();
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

	while (argc > 0) {

		if (argc < 2) {
			usage();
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
					usage();
				}
				argc -= 2;
				argv += 2;
				continue;
			}
		}

		address = parse_num(argv[0], 0, 255, "slave address");
		cmd = argv[1];
		argc -= 2;
		argv += 2;

		try {
			if (cmd == "read_inputs")  {
				if (argc < 2)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				count = parse_num(argv[1], 1, 65535, "count");
				auto vals = mb.read_discrete_inputs(address, number, count);
				printf("%i@[%s]:%s inputs %i=",
				    address, host.c_str(), port.c_str(), number);
				for (i = 0; i <= vals.max; i++) {
					printf("%i", vals[i] ? 1 : 0);
					if (i != vals.max) {
						printf(":");
					}
				}
				printf("\n");
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_input")  {
				if (argc < 1)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				auto res = mb.read_discrete_input(address, number);
				printf("%i@[%s]:%s input %i=%i\n",
				    address, host.c_str(), port.c_str(), number, res ? 1 : 0);
				argc -= 1;
				argv += 1;
			} else if (cmd == "read_coils")  {
				if (argc < 2)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				count = parse_num(argv[1], 1, 65535, "count");
				auto vals = mb.read_coils(address, number, count);
				printf("%i@[%s]:%s coils %i=",
				    address, host.c_str(), port.c_str(), number);
				for (i = 0; i <= vals.max; i++) {
					printf("%i", vals[i] ? 1 : 0);
					if (i != vals.max) {
						printf(":");
					}
				}
				printf("\n");
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_coil")  {
				if (argc < 1)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				auto res = mb.read_coil(address, number);
				printf("%i@[%s]:%s coil %i=%i\n",
				    address, host.c_str(), port.c_str(), number, res ? 1 : 0);
				argc -= 1;
				argv += 1;
			} else if (cmd == "write_coils")  {
				if (argc < 2)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				SArray<bool> vals;
				String input = argv[1];
				auto inputs = input.split(":");
				for (int64_t i = 0; i <= inputs.max; i++) {
					vals[i] = inputs[i].getll();
				}
				mb.write_coils(address, number, vals);
				argc -= 2;
				argv += 2;
			} else if (cmd == "write_coil")  {
				if (argc < 2)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				val = parse_num(argv[1], 0, 1, "coil value");
				mb.write_coil(address, number, val);
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_input_registers")  {
				if (argc < 2)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				count = parse_num(argv[1], 1, 65535, "count");
				if ((mode == M_LFLOAT || mode == M_HFLOAT) && (count % 2) != 0) {
					throw Error("float mode needs an even register count");
				}
				auto vals = mb.read_input_registers(address, number, count);
				printf("%i@[%s]:%s inputs %i=",
				    address, host.c_str(), port.c_str(), number);
				for (i = 0; i <= vals.max; i++) {
					switch(mode) {
						case M_UINT16:
							printf("%i", (uint16_t)vals[i]);
							break;
						case M_INT16:
							printf("%i", (int16_t)vals[i]);
							break;
						case M_LFLOAT:
							if (i + 1 <= vals.max) {
								float x;
								x = reg_to_f(vals[i], vals[i + 1]);
								printf("%f", x);
								i++;
							}
							break;
						case M_HFLOAT:
							if (i + 1 <= vals.max) {
								float x;
								x = reg_to_f(vals[i + 1], vals[i]);
								printf("%f", x);
								i++;
							}
							break;
					}
					if (i != vals.max) {
						printf(":");
					}
				}
				printf("\n");
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_input_register")  {
				if (argc < 1)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				if (mode == M_LFLOAT || mode == M_HFLOAT) {
					throw Error("float mode needs two registers, use read_input_registers");
				}
				auto res = mb.read_input_register(address, number);
				printf("%i@[%s]:%s input %i=",
				    address, host.c_str(), port.c_str(), number);
				switch(mode) {
					case M_UINT16:
						printf("%i", (uint16_t)res);
						break;
					case M_INT16:
						printf("%i", (int16_t)res);
						break;
					case M_LFLOAT:
					case M_HFLOAT:
						break;
				}
				printf("\n");
				argc -= 1;
				argv += 1;
			} else if (cmd == "read_holding_registers")  {
				if (argc < 2)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				count = parse_num(argv[1], 1, 65535, "count");
				if ((mode == M_LFLOAT || mode == M_HFLOAT) && (count % 2) != 0) {
					throw Error("float mode needs an even register count");
				}
				auto vals = mb.read_holding_registers(address, number, count);
				printf("%i@[%s]:%s registers %i=",
				    address, host.c_str(), port.c_str(), number);
				for (i = 0; i <= vals.max; i++) {
					switch(mode) {
						case M_UINT16:
							printf("%i", vals[i]);
							break;
						case M_INT16:
							printf("%i", (int16_t)vals[i]);
							break;
						case M_LFLOAT:
							if (i + 1 <= vals.max) {
								float x;
								x = reg_to_f(vals[i], vals[i + 1]);
								printf("%f", x);
								i++;
							}
							break;
						case M_HFLOAT:
							if (i + 1 <= vals.max) {
								float x;
								x = reg_to_f(vals[i + 1], vals[i]);
								printf("%f", x);
								i++;
							}
							break;
					}
					if (i != vals.max) {
						printf(":");
					}
				}
				printf("\n");
				argc -= 2;
				argv += 2;
			} else if (cmd == "read_holding_register")  {
				if (argc < 1)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				if (mode == M_LFLOAT || mode == M_HFLOAT) {
					throw Error("float mode needs two registers, use read_holding_registers");
				}
				auto res = mb.read_holding_register(address, number);
				printf("%i@[%s]:%s register %i=",
				    address, host.c_str(), port.c_str(), number);
				switch(mode) {
					case M_UINT16:
						printf("%i", (uint16_t)res);
						break;
					case M_INT16:
						printf("%i", (int16_t)res);
						break;
					case M_LFLOAT:
					case M_HFLOAT:
						break;
				}
				printf("\n");
				argc -= 1;
				argv += 1;
			} else if (cmd == "write_register")  {
				if (argc < 2)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				val = 0;
				switch(mode) {
					case M_UINT16:
						val = (uint16_t)parse_num(argv[1], 0, 65535, "value");
						break;
					case M_INT16:
						val = (int16_t)parse_num(argv[1], -32768, 32767, "value");
						break;
					case M_LFLOAT:
					case M_HFLOAT:
						throw Error("float mode needs two registers, use write_registers");
				}
				mb.write_register(address, number, val);
				argc -= 2;
				argv += 2;
			} else if (cmd == "write_registers")  {
				if (argc < 2)
					usage();
				number = parse_num(argv[0], 0, 65535, "number");
				SArray<uint16_t> vals;
				String input = argv[1];
				auto inputs = input.split(":");
				for (int64_t i = 0; i <= inputs.max; i++) {
					switch(mode) {
						case M_UINT16:
							vals[vals.max + 1] = (uint16_t)inputs[i].getll();
							break;
						case M_INT16:
							vals[vals.max + 1] = (int16_t)inputs[i].getll();
							break;
						case M_LFLOAT:
							{
								float x = inputs[i].getd();
								uint16_t v[2];
								f_to_reg(x, &v[0], &v[1]);
								vals[vals.max + 1] = v[0];
								vals[vals.max + 1] = v[1];
							}
							break;
						case M_HFLOAT:
							{
								float x = inputs[i].getd();
								uint16_t v[2];
								f_to_reg(x, &v[0], &v[1]);
								vals[vals.max + 1] = v[1];
								vals[vals.max + 1] = v[0];
							}
							break;
					}
				}
				mb.write_registers(address, number, vals);
				argc -= 2;
				argv += 2;
			} else if (cmd == "identification")  {
				if (argc < 1)
					usage();
				int strnum = parse_num(argv[0], 0, 255, "string number");
				String res = identification(mb, address, strnum);
				printf("%i@[%s]:%s String %i=%s\n",
				    address, host.c_str(), port.c_str(), strnum, res.c_str());
				argc -= 1;
				argv += 1;
			} else if (cmd == "bwct_set_address")  {
				if (argc < 2)
					usage();
				mb.bwct_set_address(address, parse_num(argv[0], 0, 255, "new address"), String(argv[1]));
				argc -= 2;
				argv += 2;
			} else if (cmd == "bwct_read_magcard")  {
				String res = mb.bwct_read_magcard(address);
				printf("%i@[%s]:%s Cardreader (%s)\n",
				    address, host.c_str(), port.c_str(), res.c_str());
			} else if (cmd == "bwct_fw_update")  {
				if (argc < 1)
					usage();
				mb.bwct_fw_update(address, argv[0]);
				argc -= 1;
				argv += 1;
			} else if (cmd == "nothing")  {
				// no operation
			} else
				usage();
		} catch (std::exception& e) {
			fprintf(stderr, "Error: %s\n", e.what());
			exit(1);
		}
	}
	return 0;
}

void
usage(void) {

	printf("usage: mb_tcpclient [-i] ip port [-m mode] slaveaddress cmd [cmddata] \n");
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
	printf(" identification stringnumber (MEI type 0x0e, falls back to 0x0d of older BWCT devices)\n");
	printf("  string 0 vendor\n");
	printf("  string 1 product\n");
	printf("  string 2 version\n");
	printf("  string 3 url\n");
	printf("  string 128 bwct device serial\n");
	printf("  string 129 bwct firmware serial\n");
	printf(" bwct_set_address newaddress serial\n");
	printf(" bwct_read_magcard\n");
	printf(" bwct_fw_update firmwarefile\n");
	printf(" nothing\n");
	exit(1);
}

