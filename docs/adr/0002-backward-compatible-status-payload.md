# The Status payload stays backward-compatible: flat fields are account 1, account 2 is an optional nested object

When two **Accounts** were added, account 1 stayed in the existing flat top-level fields (plus an optional `lbl`). Account 2 went into an optional nested `a2` object. With one account the payload is unchanged. Upstream firmware, the C3 build and older Core2 builds ignore `a2` and keep working against a newer **Daemon**. New fields follow the same rule: optional, and ignorable by firmware that doesn't know them.

## Considered Options

- An `accounts: [...]` array: cleaner, but it breaks every existing device and the upstream protocol.
