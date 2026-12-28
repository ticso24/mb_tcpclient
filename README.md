# mb_tcpclient

mb_tcpclient is a command line program for [Modbus](https://modbus.org)/TCP client support.
For non TCP devices it is expected to run a bridge device or software, like the [BWCT](https://www.bwct.de/) DIN-ETH-IO88 device for RS485 Modbus/RTU.

## Installation

[libbwct](https://github.com/ticso24/libbwct) and
[libbwctmb](https://github.com/ticso24/libbwctmb) are required

```sh
cmake .
make
make install
```

## Numbers

Addresses, register numbers, counts and values are decimal or hexadecimal with
`0x`:

```sh
mb_tcpclient 192.168.1.10 502 1 read_input_registers 0x3200 3
mb_tcpclient 192.168.1.10 502 1 write_register 0x10 0xff00
```

The output is always decimal.

## JSON output

With `-j` the results are printed as one JSON array at the end, with one
entry per command:

```sh
mb_tcpclient -j 192.168.1.10 502 1 read_holding_registers 0 2 1 write_coil 3 1
```

```json
[
	{
		"request" : {
			"address" : 1,
			"command" : "read_holding_registers",
			"count" : 2,
			"host" : "192.168.1.10",
			"mode" : "uint16",
			"number" : 0,
			"port" : "502"
		},
		"result" : [
			17,
			4711
		],
		"status" : "ok"
	},
	{
		"request" : {
			"address" : 1,
			"command" : "write_coil",
			"host" : "192.168.1.10",
			"number" : 3,
			"port" : "502",
			"value" : true
		},
		"status" : "ok"
	}
]
```

  * `request`: the command with its arguments, register values converted
    by the mode (`uint16`, `int16`, `lfloat`, `hfloat`)
  * `status`: `ok` or `error`
  * `result`: only for commands that read something; coils and inputs are
    booleans, float values that are NaN or Inf are `null`
  * `error`: `message` and `code`, the Modbus exception code of the device
    (e.g. 2 for an illegal data address) or 0 for other errors like
    timeouts, connection errors or invalid arguments

As in the text output, processing stops at the first error, the exit code
is 1 then.

## Bus scan

`scan` asks all device addresses for vendor, product and firmware version. It is
used without a slave address:

```sh
mb_tcpclient 192.168.1.10 502 scan
mb_tcpclient 192.168.1.10 502 scan 1-20
```

```
3@[192.168.1.10]:502 vendor=Bernd Walter Computer Technology product=RS485-SHTC3 version=2.1
7@[192.168.1.10]:502 no identification: illegal function (exception 1)
[192.168.1.10]:502 scan 1-20 finished, devices found: 2
```

  * The default are the addresses 1 to 247, which Modbus allows for devices on a
    serial line. 248 to 255 are reserved, they are only asked if the range
    includes them, e.g. `scan 1-255`. Some gateways use 255 for themselves.
  * A device is printed as soon as it is found, with `-j` all are part of the
    JSON output at the end.
  * Device files are not used, unknown devices are listed as well. Saved data
    is neither used nor changed.
  * Devices without identification are listed, if they answer with an error. The
    exceptions 10 and 11 come from the gateway and mean that there is no
    device. A device that doesn't answer unknown requests at all is not found.
  * Each missing device costs the timeout of the gateway, or 2 seconds if the
    gateway doesn't report missing devices.
  * A device connected by Ethernet may answer to every address.

With `-j` the `result` is an array with one object per device: `address`,
`vendor`, `product` and `version`, `null` if the device doesn't have it. Without
identification there is an `error` with `message` and `code` in addition. If the
scan is aborted by an error, `result` has the devices found so far.

## Device commands

With the device files of libbwctmb (see its `devices/README.md`) a device can
be identified, read completely and written with JSON:

```sh
mb_tcpclient 192.168.1.10 502 3 device_identify
mb_tcpclient 192.168.1.10 502 3 device_read
echo '{"output": [true, null, false]}' | mb_tcpclient 192.168.1.10 502 3 device_write 3 device_read
```

  * `device_identify`: vendor, product, version and the device file
  * `device_read`: vendor, product, version and all values of the device
    file, as one JSON object
  * `device_write`: writes the JSON object read from stdin. As stdin can be
    read only once, it may appear only once per call. Unknown or read-only
    names are an error, nothing is written then.

With `-j` the results are part of the JSON output as usual.

The identification and other fixed data (groups with `"poll": "once"`) are
read only once and saved per device in
`$XDG_CACHE_HOME/bwctmb/<host>_<port>_<address>.json` (default
`~/.cache/bwctmb`), so later calls don't read them again.

  * `-c dir`: other directory for the saved data
  * `-n`: don't load or save data
  * `-r`: identify the devices again, e.g. after a device was exchanged; the
    saved data is replaced
  * `-f dir`: device file directory, can be repeated, replaces the default
    `/usr/local/share/bwctmb/devices` and `/usr/local/etc/bwctmb/devices`
  * `-D json`: device config, as in mb_mqttbridge, e.g.
    `'{"device_file": "/home/me/io88-test.json"}'`, or vendor, product and
    version for devices without identification

## File records

`read_file_record` and `write_file_record` use the Modbus functions 0x14 and
0x15, which some devices like energy meters or data loggers have for their
recorded data:

```sh
mb_tcpclient 192.168.1.10 502 5 read_file_record 4 0 10
mb_tcpclient 192.168.1.10 502 5 write_file_record 4 0 17:4711
```

The arguments are the file number, the number of the first record and the
count or the values, which are converted by the mode as with registers. One
command can read up to 121 and write up to 122 registers, for more data use
several commands. Many devices only accept smaller requests, see their manual.

## Bus diagnostics

`diag_counters` reads the counters of the Modbus function 0x08 (Diagnostics)
and `diag_clear` resets them. The BWCT Ethernet gateways have them at address
255 for the RS485 channel of the TCP port:

```sh
mb_tcpclient 192.168.1.10 502 255 diag_counters
mb_tcpclient 192.168.1.10 502 255 diag_clear
```

The same counters, but with 32 bit, are part of `device_read`.

## Firmware update

Devices with bootloader (newer BWCT devices) are updated over holding registers.

```sh
mb_tcpclient 192.168.1.10 502 255 mbdfu_status
mb_tcpclient 192.168.1.10 502 255 mbdfu_update firmware.signed.bin
```

  * `mbdfu_update`: transfers the signed image, reboots the device, checks the
    version and confirms the new firmware
  * `mbdfu_test`: the same without confirming, the next reboot reverts to the
    old firmware (unless the device confirms itself after a while)
  * `mbdfu_status`, `mbdfu_confirm`: running version, confirm it

`bwct_fw_update` is the protocol of the BWCT bootloader.

Both are BWCT specific protocols, Modbus itself has no standard for firmware
updates. The registers used by `mbdfu` are described in the README of
[libbwctmb](https://github.com/ticso24/libbwctmb).

## Source Code

The source code is available under
  * GitHub: <https://github.com/ticso24/mb_tcpclient>

## License
BSD

