# HTTP API

The web server listens on port 80. The dashboard and status endpoint are
public; settings, control and maintenance require the admin password when one
is configured.

## Endpoints

| Method | Path | Auth | Purpose |
| --- | --- | --- | --- |
| GET | `/` | no | Dashboard |
| GET | `/settings` | yes | Settings form |
| POST | `/settings` | yes + CSRF | Save settings and restart |
| GET | `/api/status` | no | Live state as JSON |
| GET | `/api/settings` | yes | Settings as JSON, passwords masked |
| POST | `/api/away?on=1` | yes + CSRF | Queue away on or off |
| POST | `/api/boost?on=1` | yes + CSRF | Queue boost on or off |
| POST | `/api/restart` | yes + CSRF | Restart the device |
| POST | `/api/factory-reset` | yes + CSRF | Erase settings and restart |

The captive-portal helper routes (`/generate_204`, `/hotspot-detect.html`,
`/connecttest.txt`) redirect to `/` while the setup access point is active.

## Authentication

When an admin password is set, protected routes use HTTP basic authentication:

- User: `admin`
- Password: the value in Settings, Security, Admin password.

If the admin password is empty, protected routes are open. This is the first
boot state; set a password before putting the device on a shared network.

The server sends a standard `401` with a `WWW-Authenticate: Basic` header when
authentication is missing or wrong, so browsers show a password prompt.

HTTP basic authentication is not encryption. Use the device only on a trusted
LAN. Do not port-forward port 80.

## CSRF token

State-changing requests additionally need the token that is embedded in the
pages. It changes on every boot. Send it either as:

- a form field named `csrf`, which the built-in pages do, or
- an `X-CSRF-Token` header.

The token is required only when an admin password is set. A request without a
valid token receives `403` and a JSON error for the API routes.

To script a control request, read the token from a settings page first:

```bash
HOST=http://heru-ftx-xxxx.local
TOKEN="$(curl -s -u admin:secret "$HOST/settings" \
  | grep -o 'name="csrf" value="[^"]*"' | head -1 | cut -d'"' -f4)"
curl -s -u admin:secret -X POST "$HOST/api/away?on=1" \
  -H "X-CSRF-Token: $TOKEN"
```

For automation that runs all the time, MQTT or Modbus is a better interface:
neither needs a token, and both are designed for machine clients.

## Status JSON

`GET /api/status` returns:

```json
{
  "version": "2.0.0",
  "node": "heru_ftx",
  "friendly_name": "HERU FTX",
  "uptime": 1234,
  "wifi": {
    "connected": true,
    "ap": false,
    "ssid": "example",
    "ip": "192.168.1.226",
    "rssi": -56
  },
  "temperatures": {
    "valid": true,
    "outdoor": 12.3,
    "extract": -4.5,
    "supply": 20.1,
    "exhaust": -10.1
  },
  "fans": {"valid": true, "supply": 250, "extract": 180},
  "away": true,
  "boost": false,
  "radio": {
    "polls": 120,
    "validFrames": 238,
    "badFrames": 0,
    "timeouts": 2,
    "unknownFrames": 0,
    "lastFrameAge": 1
  }
}
```

`lastFrameAge` is `-1` until the first valid frame. Temperature values are
already divided by ten and are signed. `valid` is false until the corresponding
radio response has been decoded.

## Settings JSON

`GET /api/settings` returns the current settings without secrets:

```json
{
  "node_id": "heru_ftx",
  "friendly_name": "HERU FTX",
  "wifi": {
    "ssid": "example",
    "password_set": true,
    "ap_password_set": true,
    "static_ip": false,
    "ip": "",
    "gateway": "",
    "subnet": "255.255.255.0",
    "dns": ""
  },
  "mqtt": {
    "enabled": true,
    "host": "192.168.1.10",
    "port": 1883,
    "user": "heru",
    "password_set": true,
    "base_topic": "heru",
    "discovery": true,
    "discovery_prefix": "homeassistant"
  },
  "modbus": {"port": 502, "unit_id": 1},
  "poll_interval_ms": 1000,
  "response_timeout_ms": 120,
  "admin_password_set": true,
  "ota_password_set": true
}
```

The shape is validated by [`schema/settings.schema.json`](../schema/settings.schema.json).
A realistic example is [`schema/settings.example.json`](../schema/settings.example.json).
A `*_set` boolean is the only information about a stored secret; the secret
itself is never returned.

## Saving settings

`POST /settings` is a form submission, not a JSON API. Field names are visible
in the settings page source and in `src/main.cpp`. The server validates every
value, writes NVS only after all checks pass, and then restarts. On an error it
returns `400` with a readable page and leaves the stored settings unchanged.

The settings page sends the CSRF token as a hidden `csrf` field. A script can
submit the same form with `curl --data-urlencode`, but the GUI is the supported
path for changing settings.

## Example: read status

```bash
curl -s http://heru-ftx-xxxx.local/api/status | python3 -m json.tool
```

## Example: check the settings export

```bash
curl -s -u admin:secret http://heru-ftx-xxxx.local/api/settings \
  | python3 -m json.tool
```

## Notes

- Responses carry `Cache-Control: no-store`.
- JSON is UTF-8.
- There is no CORS header; the pages are same-origin.
- The server is the ESP32 WebServer, which handles one request at a time. A
  slow client can delay the dashboard, but it does not block the radio or
  Modbus tasks for more than the request duration.
