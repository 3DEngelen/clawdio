# Unknown usage is never reported as 0%

When **Usage** is unknown, it is sent and shown as unknown or **Stale**, never as 0%. This applies to a fresh Daemon with no reading yet, and to a response whose usage fields are missing or have changed type (that counts as a `schema_changed` failure). A 0% would read as "full quota available", which is the most misleading thing the device could show. Any new **Usage source** or parser must follow the same rule and must not default a missing value to 0.
