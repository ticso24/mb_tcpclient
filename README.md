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

## Source Code

The source code is available under
  * GitHub: <https://github.com/ticso24/mb_tcpclient>

## License
BSD

