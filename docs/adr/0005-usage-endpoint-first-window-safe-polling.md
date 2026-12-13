# The Usage endpoint comes first; the Message probe is a fallback that must not start a Session window

The **Daemon** reads **Usage** from the sessionless **Usage endpoint**. It uses the one-token **Message probe** only when the endpoint fails, and even then only when the probe cannot start a new **Session window**. If it could, the reading goes **Stale** instead. A probe costs a message, and starting a window just to measure it would burn the user's quota and move their reset time. Polling slows down when an **Account** is idle and backs off after failures (honouring `retry-after`, capped at one Session window). The details are in `daemon/polling.py`.

## Considered Options

- Message probe only (upstream's original behaviour): simple, but every poll spends quota and can open a window.
