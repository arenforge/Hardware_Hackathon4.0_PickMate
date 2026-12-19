# HTTP API

The board and the laptop simulator answer the same requests, because both run the same code
(`firmware/components/pm_core/pm_api.c`).

- Replies are JSON. A refused request is `{"ok":false,"error":"what went wrong"}` with status 400.
- POST bodies are a flat JSON object. Send them as `text/plain` to avoid a browser preflight.
- Every reply allows any origin, so a page served from elsewhere can talk to the board.

Some names come from the first prototype and were kept so saved data and the page did not have to
change: `drum…` settings belong to dropper A, `strip…` settings to dropper B, a "bay" is a section
of the sorting box, and `ir1` is the count of the order that is running, whichever magazine it uses.

## Reading

| Request | Reply |
| --- | --- |
| `GET /api/info` | `{"name":"PickMate","fw":"0.6.8-candidate","sim":false}` |
| `GET /api/state?since=N` | Everything the page shows. `ev` holds only log lines newer than `N`. |
| `GET /api/history` | `{"hist":[...],"moves":[...]}`: finished orders and stock changes, newest first. |
| `GET /api/history.csv` | The finished orders as CSV. The `ir1` column is the count. |
| `GET /api/config` | `{"cfg":{...},"limits":{"key":[min,max,default]}}` |
| `GET /api/wifi` | `{"ap","apIp","host","ssid","connected","ip"}` |

### `/api/state`

```json
{
  "name": "PickMate", "fw": "0.6.8-candidate", "sim": false, "up": 81234, "epoch": 1797489000,
  "net": { "mode": "own", "ip": "192.168.4.1", "ssid": "PickMate", "sta": "off", "staIp": "" },
  "m": {
    "state": "running", "fault": "none", "wait": "none", "active": true,
    "recovery": 0, "attempt": 0, "beltTailMs": 0, "dropper": 0, "run": [0, 0, 0],
    "orderId": 3, "sku": "M4x10", "note": "",
    "target": 20, "steps": 392, "ir1": 7, "ir2": 0, "miss": 0, "stray": 0, "bay": 0,
    "elapsed": 15200, "cycle": 0, "drum": 0, "servo": 20, "buzz": false,
    "eye": [1, 0], "ir": [0, 1, 0], "pockets": "00000000000000000000"
  },
  "loaded": "M4x10",
  "bays": [{ "state": "filling", "orderId": 3, "sku": "M4x10", "qty": 0, "result": "unverified" }],
  "queue": [{ "id": 4, "sku": "M4x25", "qty": 8, "bay": -1, "note": "" }],
  "skus": [{ "slot": 0, "id": "M4x10", "name": "M4 x 10 mm", "stock": 33, "reorder": 5, "picked": 7 }],
  "totals": { "orders": 2, "pieces": 20 }, "histN": 2, "cfgN": 1,
  "ev": [{ "s": 12, "t": 80100, "l": 0, "x": "Dropper A: order #3, target 20" }],
  "seq": 12
}
```

- `m.state`: `idle`, `moving` (the box is turning to its section), `running` (the dropper is
  releasing screws), `flushing` (the count is reached and the belt is carrying the last screws),
  `paused`, `fault`.
- `m.dropper`: 0 for magazine A, 1 for magazine B, -1 before the first order.
- `m.ir1`: screws counted so far in this order. `m.target`: screws asked for.
- `m.recovery`: 0 normally; while freeing a stuck screw 1 backing up, 2 pausing, 3 going forward
  again, 4 pausing before the next shake. `m.attempt`: tries in a row without a screw coming out
  (3 at most; a counted screw sets it back to 0).
- `m.pulses`: screws each magazine's sensor has seen since power-up, order or not: magazine A,
  magazine B. Useful for checking a sensor by dropping a screw past it.
- `m.run`: the motor test, one number each for dropper A, dropper B and the belt: 1 kept running
  forward, -1 backward, 0 not.
- `m.beltTailMs`: milliseconds the belt still has to run after the count was reached.
- `m.fault`: `none`, `empty` (no screws came out after three tries), `motor` (a count arrived that
  should not have).
- `m.wait` (why the first waiting order has not started): `none`, `start` (press Start),
  `changeover` (no magazine holds that screw), `bays` (no empty box section), `stock` (the stock
  list is too low).
- `m.eye`: what each magazine's own sensor sees right now, as 0 or 1: magazine A, magazine B.
  1 means it reads differently from its resting level, which the firmware learns while the
  machine is idle. Always 0 for a magazine set to run without a sensor.
- `m.ir`: what each sensor header sees right now: IR3 (J7), IR1 (J5), IR2 (J6).
- `m.stray`: counts that should not have happened. `m.steps`: half-steps the dropper has turned.
- `m.ir2`, `m.miss`, `m.cycle`, `m.drum`, `m.buzz`, `m.pockets` and `loaded` are left from the
  first prototype and carry nothing for this machine.
- `bays` lists only the sections that are switched on (the `bayCount` setting): one entry for a
  single box. `state`: `free`, `filling`, `ready`. `qty` is the count so far while filling, and
  final once it is `ready`.
- `result`: `unverified` (the count reached the number asked for) or `aborted` (stopped early, by Stop or after a fault). The names `ok`, `short`, `over`
  and `mismatch` exist, but this firmware does not produce them.
- `skus` is the screw list. `slot` is each screw's place in it; the `magazineA` and `magazineB`
  settings hold that number plus 1.
- `ev[].l`: 0 information, 1 warning, 2 error. `t` is milliseconds since power-up.
- `histN` and `cfgN` change when the history or the settings change, so the page knows when to reload them.

## Doing

| Request | Body | What it does |
| --- | --- | --- |
| `POST /api/order` | `{"sku":"M4x10","qty":20,"bay":-1,"note":""}` | Adds an order to the queue (8 at most, 1 to 999 screws). `bay` is -1 for the first empty section, or the number of a section that is switched on, from 0. Replies `{"ok":true,"id":5}`. It does not start by itself. |
| `POST /api/control` | `{"action":"start"}` | `start` runs the first waiting order. `pause`, `resume`. `done` ends the belt run after the count is reached, when the screws are already in the box. `hold` stops the dropper by hand and `feed` runs it by hand during that belt run; neither changes the count. `abort` or `stop` ends the running order or a motor test and switches every motor off. Also `{"action":"time","epoch":1797489000}` to set the clock. |
| `POST /api/order/cancel` | `{"id":5}` | Removes a waiting order. |
| `POST /api/bay/clear` | `{"bay":-1}` | Marks the box as emptied. With several sections: a section number, or `-1` for all. |
| `POST /api/stock` | `{"sku":"...","delta":50,"reason":"Refill"}` or `{"sku":"...","set":40}` | Adds to the stock, or sets it. Refused while an order is running. |
| `POST /api/sku` | `{"id":"M4x20","name":"M4 x 20 mm","stock":0,"reorder":5}` | Adds or changes a screw type (8 at most). |
| `POST /api/sku/delete` | `{"id":"M4x20"}` | Removes one that no magazine holds. |
| `POST /api/jog` | `{"axis":"m1","n":256}` | Moves one motor by hand: `m1` (dropper A), `m2` (dropper B), `m3` (belt), by -512 to 512 half-steps. `{"axis":"m1run","n":1}` keeps that motor turning: `n` is 1 for forward, -1 for backward, 0 to stop; it stops by itself after 2 minutes, and no order can start meanwhile. `{"axis":"servodeg","n":90}` moves the servo to an angle from 0 to 180. All refused while an order is running. |
| `POST /api/config` | `{"beltRpm10":150,"transportAMs":8000}` | Changes settings. Only while no order is running. |
| `POST /api/config/reset` | `{}` | Factory settings. Stock and history are kept. |
| `POST /api/wifi` | `{"ssid":"Lab","pass":"..."}` | Board only. Joins a network; an empty `ssid` forgets it. |
| `POST /api/load` | `{"sku":"M4x10"}` | Left from the first prototype. It has no effect on which magazine runs. |

A normal order is three requests: `POST /api/order`, `POST /api/control` with `start`, and, once
`bays` shows `ready`, `POST /api/bay/clear`.

## Simulator only

`GET /api/sim` and `POST /api/sim` with `{"tray":0}`, `{"tray":-1}` (magazine A: empty it, or
refill it to the stock figure), `{"missRate":20}` (percent of turns that release nothing),
`{"ir1Blind":10}`, `{"ir2Blind":30}` (percent of screws sensor A or sensor B fails to see),
`{"speed":5}`. The reply also says what really fell into each box section (`box`).

## Settings

| Key | Meaning | Default |
| --- | --- | --- |
| `magazineA`, `magazineB` | Which screw each magazine holds: its `slot` plus 1. 0 switches the magazine off | 1, 2 |
| `sensorA`, `sensorB` | Which sensor header each magazine counts with: 1 (IR1), 2 (IR2) or 3 (IR3). 0 is its own: IR1 for A, IR2 for B. Two magazines cannot share a header. 4 is no sensor: the magazine counts by the turns of its dropper | 0, 0 |
| `grooves`, `teeth` | Screws that dropper A, dropper B, releases in one turn. Used only by a magazine set to no sensor | 6, 6 |
| `drumRpm10`, `drumDir`, `drumSteps` | Dropper A: speed in tenths of rpm, direction (1 or -1), motor steps per turn | 100, 1, 4096 |
| `stripRpm10`, `stripDir`, `stripSteps` | Dropper B: the same | 120, 1, 4096 |
| `beltRpm10`, `beltDir`, `beltSteps` | Belt: the same | 120, 1, 4096 |
| `transportAMs`, `transportBMs` | How long the belt runs after the last screw from A, from B | 20000, 20000 |
| `noFlowMs` | Time with no count before the dropper tries to free a screw | 2500 |
| `jamShakes` | Back-and-forward shakes in one try to free a screw | 2 |
| `jamBackSteps`, `jamForwardSteps` | Half-steps backward, then forward, in each shake | 64, 64 |
| `jamRpm10`, `jamSettleMs` | Speed while freeing, and the pause between back and forward | 50, 100 |
| `irLow`, `irBLow` | 1 if the output of magazine A's sensor, of magazine B's, goes low on a screw. Used only for the first moments after power-up, before the resting level has been learned | 1, 1 |
| `sensorActiveMs`, `sensorClearMs` | A screw counts after being seen this long; the sensor is ready again after being clear this long | 2, 5 |
| `bayCount` | Sections of the box in use: 1 for a single box, up to 4 | 1 |
| `bay0` to `bay3` | Servo angle for each section (`bay0` is the single box) | 20, 65, 110, 155 |
| `servoMinUs`, `servoMaxUs` | Servo pulse at 0° and 180° | 500, 2400 |
| `settleMs` | Wait after the servo moves, before the dropper starts | 600 |

`GET /api/config` also lists settings left from the first prototype (`d1`, `d2`, `dEnd`,
`dropWaitMs`, `retry`, `quietMs`, `buzzer`,
`autostart`, `hold`). They have no effect on how this machine runs.
