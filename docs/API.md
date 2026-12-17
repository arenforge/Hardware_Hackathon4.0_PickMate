# HTTP API

The board, the laptop simulator and the browser demo all answer the same requests, because all
three run the same code (`firmware/components/pm_core/pm_api.c`).

- Replies are JSON. A refused request is `{"ok":false,"error":"what went wrong"}` with status 400.
- POST bodies are a flat JSON object. Send them as `text/plain` to avoid a browser preflight.
- Every reply allows any origin, so a page served from elsewhere can talk to the board.

## Reading

| Request | Reply |
| --- | --- |
| `GET /api/info` | `{"name":"PickMate","fw":"0.1.0","sim":false}` |
| `GET /api/state?since=N` | Everything the page shows. `ev` holds only log lines newer than `N`. |
| `GET /api/history` | `{"hist":[...],"moves":[...]}`: finished orders and stock changes, newest first. |
| `GET /api/history.csv` | The finished orders as CSV. |
| `GET /api/config` | `{"cfg":{...},"limits":{"key":[min,max,default]}}` |
| `GET /api/wifi` | `{"ap","apIp","host","ssid","connected","ip"}` |

### `/api/state`

```json
{
  "name": "PickMate", "fw": "0.1.0", "sim": false, "up": 81234, "epoch": 1797489000,
  "net": { "mode": "own", "ip": "192.168.4.1", "ssid": "PickMate", "sta": "off", "staIp": "" },
  "m": {
    "state": "running", "fault": "none", "wait": "none", "active": true,
    "orderId": 3, "sku": "M4x10", "note": "Table 12",
    "target": 20, "steps": 9, "ir1": 7, "ir2": 5, "miss": 1, "stray": 0, "bay": 0,
    "elapsed": 15200, "cycle": 41, "drum": 44, "servo": 65, "buzz": false,
    "ir": [0, 0, 1], "pockets": "11101111222323330000"
  },
  "loaded": "M4x10",
  "bays": [{ "state": "filling", "orderId": 3, "sku": "M4x10", "qty": 5, "result": "ok" }],
  "queue": [{ "id": 4, "sku": "M4x25", "qty": 8, "bay": -1, "note": "" }],
  "skus": [{ "id": "M4x10", "name": "M4 × 10 mm", "stock": 13, "reorder": 5, "picked": 7 }],
  "totals": { "orders": 2, "pieces": 20 }, "histN": 2, "cfgN": 1,
  "ev": [{ "s": 12, "t": 80100, "l": 0, "x": "Order #3 started: 20 x M4x10 into the box" }],
  "seq": 12
}
```

- `m.state`: `idle`, `moving` (box turning), `running`, `flushing` (clearing the strip), `paused`, `fault`.
- `m.fault`: `none`, `empty` (no screws coming out), `motor`.
- `m.wait` (why the next order has not started): `none`, `start`, `changeover`, `bays`, `stock`.
- `m.pockets`: one character per pocket, from the drum to the end of the strip.
  `0` empty, `1` dropped and not checked yet, `2` seen by IR 1, `3` seen by both, `4` empty groove.
- `bays` lists only the bays that are switched on (the `bayCount` setting): one entry for the single box.
- `bays[].state`: `free`, `filling`, `ready`. `result`: `ok`, `mismatch`, `over`, `short`, `aborted`, `unverified`.
- `ev[].l`: 0 information, 1 warning, 2 error. `t` is milliseconds since power-up.
- `histN` and `cfgN` change when the history or the settings change, so the page knows when to reload them.

## Doing

| Request | Body | What it does |
| --- | --- | --- |
| `POST /api/order` | `{"sku":"M4x10","qty":20,"bay":-1,"note":"Table 12"}` | Adds an order. `bay` is -1 for the first empty one, or a bay that is switched on (0 with one box). Replies `{"ok":true,"id":5}`. |
| `POST /api/order/cancel` | `{"id":5}` | Removes a waiting order. |
| `POST /api/control` | `{"action":"start"}` | `start`, `pause`, `resume`, `abort`, `mute`. Also `{"action":"time","epoch":1797489000}` to set the clock. |
| `POST /api/bay/clear` | `{"bay":-1}` | Marks the box as emptied. With several bays: a bay number, or `-1` for all. |
| `POST /api/load` | `{"sku":"M4x25"}` | Says which screw is in the magazine now. |
| `POST /api/stock` | `{"sku":"...","delta":100,"reason":"Refill"}` or `{"sku":"...","set":250}` | Adds to the stock, or sets it. |
| `POST /api/sku` | `{"id":"M3x8-SHCS","name":"M3 × 8 Socket Head","stock":0,"reorder":20}` | Adds or changes a screw type (8 at most). |
| `POST /api/sku/delete` | `{"id":"M3x8-SHCS"}` | Removes one. |
| `POST /api/jog` | `{"axis":"drum","n":1}` | Moves by hand. `axis`: `drum`, `strip` (grooves or pockets), `drumfine`, `stripfine` (steps), `servo` (a bay that is switched on), `servodeg` (angle), `buzzer`. |
| `POST /api/config` | `{"d1":12,"d2":15}` | Changes settings. Only while no order is running. |
| `POST /api/config/reset` | `{}` | Factory settings. |
| `POST /api/wifi` | `{"ssid":"Lab","pass":"..."}` | Board only. Joins a network; an empty `ssid` forgets it. |

## Simulator only

`GET /api/sim` and `POST /api/sim` with `{"tray":0}`, `{"tray":-1}` (the magazine: empty it, or refill to the stock figure),
`{"missRate":20}`, `{"ir1Blind":10}`, `{"ir2Blind":30}` (percent), `{"speed":5}`.

## Settings

| Key | Meaning | Default |
| --- | --- | --- |
| `drumSteps`, `stripSteps` | Motor steps per turn | 4096 |
| `grooves`, `teeth` | Grooves on the drum, pockets per sprocket turn | 6, 6 |
| `drumRpm10`, `stripRpm10` | Speed in tenths of rpm | 100, 120 |
| `drumDir`, `stripDir` | 1 or -1 | 1 |
| `fast` | Drop while the strip moves | 0 |
| `hold` | Keep the motor coils on when idle | 0 |
| `verify` | 0 off, 1 IR 1 only, 2 IR 1 and IR 2 | 2 |
| `d1`, `d2`, `dEnd` | Pockets from the drum to IR 1, IR 2 and the end of the strip | 12, 15, 19 |
| `irLow` | 1 if the sensor output goes low on a screw | 1 |
| `dropSensor`, `dropWaitMs` | Third sensor at the drum exit, and how long to wait for it | 0, 350 |
| `retry` | Empty grooves in a row before stopping | 6 |
| `bayCount` | Boxes to fill: 1 for a single box, up to 4 bays on the servo | 1 |
| `bay0` to `bay3` | Servo angle for each bay (`bay0` is the single box) | 20, 65, 110, 155 |
| `servoMinUs`, `servoMaxUs` | Servo pulse at 0° and 180° | 500, 2400 |
| `settleMs` | Wait after the box turns | 600 |
| `autostart` | 1 starts orders as soon as they are queued | 1 |
| `buzzer` | 1 on, 0 off | 1 |
