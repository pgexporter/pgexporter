# pgexporter configuration

The configuration is loaded from either the path specified by the `-c` flag or `/etc/pgexporter/pgexporter.conf`.

The configuration of `pgexporter` is split into sections using the `[` and `]` characters.

The main section, called `[pgexporter]`, is where you configure the overall properties
of `pgexporter`.

Other sections doesn't have any requirements to their naming so you can give them
meaningful names like `[primary]` for the primary [PostgreSQL](https://www.postgresql.org)
instance.

All properties are in the format `key = value`.

The characters `#` and `;` can be used for comments; must be the first character on the line.
The `Bool` data type supports the following values: `on`, `yes`, `1`, `true`, `off`, `no`, `0` and `false`.

See a [sample](./etc/pgexporter.conf) configuration for running `pgexporter` on `localhost`.

## [pgexporter]

| Property | Default | Unit | Required | Description |
|----------|---------|------|----------|-------------|
| host | | String | Yes | The bind address for pgexporter |
| unix_socket_dir | | String | Yes | The Unix Domain Socket location. Can interpolate environment variables (e.g., `$HOME`) |
| metrics | | Int | Yes | The metrics port |
| metrics_path | | String | No | Path to customized metrics (either a YAML file or a directory with YAML files). Can interpolate environment variables (e.g., `$HOME`) |
| metrics_cache_max_age | 0 | String | No | The duration to keep in cache a Prometheus (metrics) response. If set to zero, the caching will be disabled. Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| metrics_cache_max_size | 256k | String | No | The maximum amount of data to keep in cache when serving Prometheus responses. Changes require restart. This parameter determines the size of memory allocated for the cache even if `metrics_cache_max_age` or `metrics` are disabled. Its value, however, is taken into account only if `metrics_cache_max_age` is set to a non-zero value. Supports suffixes: 'B' (bytes), the default if omitted, 'K' or 'KB' (kilobytes), 'M' or 'MB' (megabytes), 'G' or 'GB' (gigabytes).|
| metrics_query_timeout | 0 | String | No | The timeout for metric SQL queries. If set to 0, no timeout is applied. Minimum value is 50ms when set. Supports suffixes: 'ms' (milliseconds, default), 's' (seconds), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| history | | Int | No | The history JSON API port. If unset, the history module is disabled. See `HISTORY.md`. Changes require restart. |
| history_interval | 0 | String | No | The minimum time between saved snapshots of your metrics. Whenever Prometheus (or any client) scrapes the `/metrics` endpoint, a snapshot is always saved. If another scrape already saved a snapshot within this period, the automatic timer skips. When set to zero, the automatic timer is disabled entirely and snapshots are only saved on incoming scrapes. The maximum supported interval is approximately 24.8 days; larger values are capped to that maximum and a warning is logged. Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| history_retention | 0 | String | No | How long records are kept before being pruned. If set to zero, records are kept forever. Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| history_backend | `sqlite` | String | No | The history storage backend. Valid options: `sqlite`, `postgresql`, `timescaledb`. An unrecognized value is rejected at startup. Only takes effect when `history` is set. Changes require restart. |
| history_path | | String | No | Filesystem path to the history storage file (used by the `sqlite` backend). Can interpolate environment variables (e.g., `$HOME`). |
| history_postgresql_host | | String | No | Host of the PostgreSQL server holding the history (used by the `postgresql` and `timescaledb` backends). A value starting with `/` is treated as a Unix domain socket directory. Required when `history_backend` is `postgresql` or `timescaledb` and `history` is set. Changes require restart. |
| history_postgresql_port | 5432 | Int | No | Port of the PostgreSQL server holding the history (used by the `postgresql` and `timescaledb` backends). Changes require restart. |
| history_postgresql_database | `pgexporter_history` | String | No | Database holding the history schema (used by the `postgresql` and `timescaledb` backends). Changes require restart. |
| history_postgresql_user | | String | No | Role used to connect to the history database (used by the `postgresql` and `timescaledb` backends). Required when `history_backend` is `postgresql` or `timescaledb` and `history` is set. Changes require restart. |
| history_postgresql_password_file | | String | No | Encrypted single-entry credential file for `history_postgresql_user`, in the same format as `pgexporter_users.conf` and managed with `pgexporter-admin`. May be omitted when the history server accepts `trust` or `peer` authentication. Can interpolate environment variables (e.g., `$HOME`). Changes require restart. |
| history_postgresql_tls | `off` | String | No | TLS mode for the connection to the history database. Valid options: `off`, `try`, `on`. `on` requires `history_postgresql_tls_ca_file`. Changes require restart. |
| history_postgresql_tls_cert_file | | String | No | Client certificate for the connection to the history database. Can interpolate environment variables (e.g., `$HOME`). Changes require restart. |
| history_postgresql_tls_key_file | | String | No | Client key for the connection to the history database. Can interpolate environment variables (e.g., `$HOME`). Changes require restart. |
| history_postgresql_tls_ca_file | | String | No | Certificate Authority (CA) file for the connection to the history database. Can interpolate environment variables (e.g., `$HOME`). Changes require restart. |
| history_cert_file | | String | No | Certificate file for TLS for the history JSON API. This file must be owned by either the user running pgexporter or root. |
| history_key_file | | String | No | Private key file for TLS for the history JSON API. This file must be owned by either the user running pgexporter or root. Additionally permissions must be at least `0640` when owned by root or `0600` otherwise. |
| history_ca_file | | String | No | Certificate Authority (CA) file for TLS for the history JSON API. This file must be owned by either the user running pgexporter or root. |
| bridge | | Int | No | The bridge port |
| bridge_endpoints | | String | No | A comma-separated list of bridge endpoints specified by host:port |
| bridge_cache_max_age | `5m` | String | No | The duration to keep in cache a Prometheus (metrics) response. If set to zero, the caching will be disabled. Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| bridge_cache_max_size | `10M` | String | No | The maximum amount of data to keep in cache when serving bridge responses. Changes require restart. If set to zero, the caching will be disabled. Supports suffixes: 'B' (bytes), the default if omitted, 'K' or 'KB' (kilobytes), 'M' or 'MB' (megabytes), 'G' or 'GB' (gigabytes).|
| bridge_json | | Int | No | The bridge JSON port |
| bridge_json_cache_max_size | `10M` | String | No | The maximum amount of data to keep in cache when serving bridge JSON responses. Changes require restart. Supports suffixes: 'B' (bytes), the default if omitted, 'K' or 'KB' (kilobytes), 'M' or 'MB' (megabytes), 'G' or 'GB' (gigabytes).|
| bridge_history | | Int | No | The port for the bridge history JSON API. If unset, bridge history is disabled. Requires `bridge_endpoints`. SQLite also requires `bridge_history_path`. TLS uses the `bridge_cert_file`, `bridge_key_file` and `bridge_ca_file` keys. See `HISTORY.md`. Changes require restart. |
| bridge_history_interval | 0 | String | No | The minimum time between saved snapshots of bridge metrics. Whenever a client scrapes the bridge endpoint, a snapshot is always saved. If another scrape already saved a snapshot within this period, the automatic timer skips. When set to zero, the automatic timer is disabled entirely and snapshots are only saved on incoming scrapes. Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| bridge_history_retention | 0 | String | No | How long bridge history records are kept before being pruned. If set to zero, records are kept forever. Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| bridge_history_backend | `sqlite` | String | No | The bridge history storage backend. Valid options: `sqlite`, `postgresql`, `timescaledb`. Only takes effect when `bridge_history` is set. Changes require restart. |
| bridge_history_path | | String | No | Filesystem path to the bridge history storage file (used by the `sqlite` backend). Must differ from `history_path`. Can interpolate environment variables (e.g., `$HOME`). |
| bridge_history_postgresql_host | | String | No | Host of the PostgreSQL server holding the bridge history (used by the `postgresql` and `timescaledb` backends). A value starting with `/` is treated as a Unix domain socket directory. Required when `bridge_history_backend` is `postgresql` or `timescaledb` and `bridge_history` is set. Changes require restart. |
| bridge_history_postgresql_port | 5432 | Int | No | Port of the PostgreSQL server holding the bridge history (used by the `postgresql` and `timescaledb` backends). Changes require restart. |
| bridge_history_postgresql_database | `pgexporter_bridge_history` | String | No | Database holding the bridge history schema (used by the `postgresql` and `timescaledb` backends). Must differ from `history_postgresql_database` when both stores use the same host and port. Changes require restart. |
| bridge_history_postgresql_user | | String | No | Role used to connect to the bridge history database (used by the `postgresql` and `timescaledb` backends). Required when `bridge_history_backend` is `postgresql` or `timescaledb` and `bridge_history` is set. Changes require restart. |
| bridge_history_postgresql_password_file | | String | No | Encrypted single-entry credential file for `bridge_history_postgresql_user`, in the same format as `pgexporter_users.conf` and managed with `pgexporter-admin`. May be omitted when the server accepts `trust` or `peer` authentication. Can interpolate environment variables (e.g., `$HOME`). Changes require restart. |
| bridge_history_postgresql_tls | `off` | String | No | TLS mode for the connection to the bridge history database. Valid options: `off`, `try`, `on`. `on` requires `bridge_history_postgresql_tls_ca_file`. Changes require restart. |
| bridge_history_postgresql_tls_cert_file | | String | No | Client certificate for the connection to the bridge history database. Can interpolate environment variables (e.g., `$HOME`). Changes require restart. |
| bridge_history_postgresql_tls_key_file | | String | No | Client key for the connection to the bridge history database. Can interpolate environment variables (e.g., `$HOME`). Changes require restart. |
| bridge_history_postgresql_tls_ca_file | | String | No | Certificate Authority (CA) file for the connection to the bridge history database. Can interpolate environment variables (e.g., `$HOME`). Changes require restart. |
| management | 0 | Int | No | The remote management port (disable = 0) |
| cache | `on` | Bool | No | Cache connection |
| alerts | `off` | Bool | No | Enable or disable alerting. If enabled, built-in alerts are parsed and evaluated. Automatically enabled when `--alerts` CLI flag is used. See `ALERT.md` for a list of built-in alerts. |
| alerts_path | | String | No | Path to a custom alert definitions YAML file. Allows adding new alerts or overriding built-in defaults. Can interpolate environment variables (e.g., `$HOME`). |
| log_type | console | String | No | The logging type (console, file, syslog) |
| log_level | info | String | No | The logging level, any of the (case insensitive) strings `FATAL`, `ERROR`, `WARN`, `INFO` and `DEBUG` (that can be more specific as `DEBUG1` thru `DEBUG5`). Debug level greater than 5 will be set to `DEBUG5`. Invalid values are rejected |
| log_path | pgexporter.log | String | No | The log file location. Can be a strftime(3) compatible string. Can interpolate environment variables (e.g., `$HOME`) |
| log_rotation_age | 0 | String | No | The age that will trigger a log file rotation. If expressed as a positive number, is managed as seconds. Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). A value of `0` disables. |
| log_rotation_size | 0 | String | No | The size of the log file that will trigger a log rotation. Supports suffixes: 'B' (bytes), the default if omitted, 'K' or 'KB' (kilobytes), 'M' or 'MB' (megabytes), 'G' or 'GB' (gigabytes). A value of `0` (with or without suffix) disables. |
| log_line_prefix | %Y-%m-%d %H:%M:%S | String | No | A strftime(3) compatible string to use as prefix for every log line. Must be quoted if contains spaces. |
| log_mode | append | String | No | Append to or create the log file (append, create) |
| blocking_timeout | 30s | String | No | The duration the process will be blocking for a connection (disable = 0). Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| authentication_timeout | 5s | String | No | The duration allowed for authentication. Supports suffixes: 'ms' (milliseconds), 's' (seconds, default), 'm' (minutes), 'h' (hours), 'd' (days), 'w' (weeks). |
| tls | `off` | Bool | No | Enable Transport Layer Security (TLS) |
| tls_cert_file | | String | No | Certificate file for TLS. This file must be owned by either the user running pgexporter or root. Can interpolate environment variables (e.g., `$HOME`) |
| tls_key_file | | String | No | Private key file for TLS. This file must be owned by either the user running pgexporter or root. Additionally permissions must be at least `0640` when owned by root or `0600` otherwise. Can interpolate environment variables (e.g., `$HOME`) |
| tls_ca_file | | String | No | Certificate Authority (CA) file for TLS. This file must be owned by either the user running pgexporter or root. Can interpolate environment variables (e.g., `$HOME`) |
| metrics_cert_file | | String | No | Certificate file for TLS for Prometheus metrics. This file must be owned by either the user running pgexporter or root. |
| metrics_key_file | | String | No | Private key file for TLS for Prometheus metrics. This file must be owned by either the user running pgexporter or root. Additionally permissions must be at least `0640` when owned by root or `0600` otherwise. |
| metrics_ca_file | | String | No | Certificate Authority (CA) file for TLS for Prometheus metrics. This file must be owned by either the user running pgexporter or root.  |
| console_cert_file | | String | No | Certificate file for TLS for the web console. This file must be owned by either the user running pgexporter or root. |
| console_key_file | | String | No | Private key file for TLS for the web console. This file must be owned by either the user running pgexporter or root. Additionally permissions must be at least `0640` when owned by root or `0600` otherwise. |
| console_ca_file | | String | No | Certificate Authority (CA) file for TLS for the web console. This file must be owned by either the user running pgexporter or root. |
| bridge_cert_file | | String | No | Certificate file for TLS for the bridge and bridge/JSON endpoints. This file must be owned by either the user running pgexporter or root. |
| bridge_key_file | | String | No | Private key file for TLS for the bridge and bridge/JSON endpoints. This file must be owned by either the user running pgexporter or root. Additionally permissions must be at least `0640` when owned by root or `0600` otherwise. |
| bridge_ca_file | | String | No | Certificate Authority (CA) file for TLS for the bridge and bridge/JSON endpoints. This file must be owned by either the user running pgexporter or root. |
| scrape_cert_file | | String | No | Client certificate file presented by the console/bridge when scraping a `https://` Prometheus endpoint. Only needed if the target enforces mutual TLS. |
| scrape_key_file | | String | No | Client private key file presented by the console/bridge when scraping a `https://` Prometheus endpoint. Only needed if the target enforces mutual TLS. |
| scrape_ca_file | | String | No | Certificate Authority (CA) file used to verify a `https://` Prometheus endpoint's certificate when the console or bridge scrape it. Optional — without it, the scrape still succeeds over TLS, just unverified. |
| ev_backend | `auto` | String | No | Event loop backend: `auto`, `io_uring`, `epoll` (Linux), or `kqueue` (BSD/macOS). Linux defaults to io_uring when built with liburing and supported kernel, else epoll |
| keep_alive | on | Bool | No | Have `SO_KEEPALIVE` on sockets |
| nodelay | on | Bool | No | Have `TCP_NODELAY` on sockets |
| non_blocking | on | Bool | No | Have `O_NONBLOCK` on sockets |
| backlog | 16 | Int | No | The backlog for `listen()`. Minimum `16` |
| hugepage | `try` | String | No | Huge page support (`off`, `try`, `on`) |
| pidfile | | String | No | Path to the PID file |
| update_process_title | `verbose` | String | No | The behavior for updating the operating system process title. Allowed settings are: `never` (or `off`), does not update the process title; `strict` to set the process title without overriding the existing initial process title length; `minimal` to set the process title to the base description; `verbose` (or `full`) to set the process title to the full description. Please note that `strict` and `minimal` are honored only on those systems that do not provide a native way to set the process title (e.g., Linux). On other systems, there is no difference between `strict` and `minimal` and the assumed behaviour is `minimal` even if `strict` is used. `never` and `verbose` are always honored, on every system. On Linux systems the process title is always trimmed to the initial length of the command line and the environment, and to at most 255 characters, while on systems that provide a native way to set the process title it can be longer. |
| extensions | | String | No | Comma-separated list of extensions to enable globally. If specified, only listed extensions will be enabled for metrics collection. If empty, all extensions are disabled. If not specified, all detected extensions are enabled by default. |
| collectors | | String | No | Comma-separated list of collectors to enable. If specified, only listed collectors will produce metrics. See [Collector Configuration](#collector-configuration) for the names. |
| exclude_collectors | | String | No | Comma-separated list of collectors to exclude. Listed collectors will be skipped during metrics collection. See [Collector Configuration](#collector-configuration) for the names. |

## Server section

| Property | Default | Unit | Required | Applies To | Description |
|----------|---------|------|----------|------------|-------------|
| host | | String | Yes | All | The address of the PostgreSQL instance or Prometheus endpoint |
| port | | Int | Yes | All | The port of the PostgreSQL instance or Prometheus endpoint |
| type | postgresql | String | No | All | The server type: `postgresql` or `prometheus` |
| user | | String | Conditional | PostgreSQL | The user name. Required for `postgresql` type |
| data_dir | | String | No | PostgreSQL | The location of the data directory |
| wal_dir | | String | No | PostgreSQL | The location of the WAL directory |
| tls | `try` | String | No | PostgreSQL | TLS negotiation policy for this server. `off` skips the PostgreSQL `SSLRequest` and connects without TLS. `try` sends the `SSLRequest` and upgrades if the server offers TLS, otherwise proceeds without TLS (preserves previous behavior). `on` sends the `SSLRequest` and fails the connection if the server declines; `on` also requires `tls_ca_file` to be set so the server certificate can be verified |
| tls_cert_file | | String | No | All | Certificate file for TLS. This file must be owned by either the user running pgexporter or root. Can interpolate environment variables (e.g., `$HOME`) |
| tls_key_file | | String | No | All | Private key file for TLS. This file must be owned by either the user running pgexporter or root. Additionally permissions must be at least `0640` when owned by root or `0600` otherwise. Can interpolate environment variables (e.g., `$HOME`) |
| tls_ca_file | | String | No | All | Certificate Authority (CA) file for TLS. This file must be owned by either the user running pgexporter or root. Can interpolate environment variables (e.g., `$HOME`) |
| extensions | | String | No | PostgreSQL | Comma-separated list of extensions to enable for this specific server. Overrides global extensions setting. If specified, only listed extensions will be enabled. If empty, all extensions are disabled for this server. |

Note, that PostgreSQL 15+ is required for PostgreSQL servers.

Note, that if `host` starts with a `/` it represents a path and `pgexporter` will connect using a Unix Domain Socket.

## Server Types

The `type` property defines how pgexporter interacts with the server:

- **`postgresql`** (default): PostgreSQL database server for direct metrics collection. Requires `user` property and establishes database connections.
- **`prometheus`**: Prometheus-compatible HTTP endpoint for metrics scraping. No `user` property required. Metrics pass through unchanged.

## Extension Configuration

The `extensions` property allows fine-grained control over which PostgreSQL extensions are monitored for metrics collection.

**Behavior:**
- **Not specified**: All detected extensions are enabled (default behavior)
- **Empty value** (`extensions =`): All extensions are disabled
- **Comma-separated list** (`extensions = pg_stat_statements, timescaledb`): Only listed extensions are enabled

**Hierarchy:**
- Server-specific `extensions` setting overrides global setting
- Global `extensions` setting applies to all servers without specific configuration
- Default behavior when no configuration is present

**Examples:**
```
# Enable only specific extensions globally
[pgexporter]
extensions = pg_stat_statements, timescaledb

# Override for specific server
[primary]
extensions = pg_stat_statements

# Disable all extensions for a server
[replica1]
extensions = 

# No extensions setting - inherits global or default
[replica2]
```

## Collector Configuration

Every metric query has a collector name. The `collectors` and `exclude_collectors` properties (and the
`-C` / `-X` command line options) use these names to decide which metrics are produced.

**Where to find the names:**
- **Built-in metrics**: the `collector:` values in `contrib/yaml/postgresql-<version>.yaml` for your
  PostgreSQL version (15, 16, 17, 18 or 19). These files are generated
  from `src/include/internal.h`. Newer versions have more collectors
- **Extension metrics**: the name of the extension, for example `pg_stat_statements`
- **`settings`**: the `pgexporter_pg_settings_*` metrics
- **`extensions_list`**: the `pgexporter_postgresql_extension_info` metric
- **Custom metrics**: the `collector` you set in your own YAML files under `metrics_path`

To list the built-in collector names for PostgreSQL 18:
```
grep "collector:" contrib/yaml/postgresql-18.yaml | sed 's/.*collector: *//' | sort -u
```

**Behavior:**
- **`collectors`**: only the listed collectors produce metrics
- **`exclude_collectors`**: all collectors except the listed ones produce metrics
- Names are not validated, so a misspelled name matches nothing
- Do not put the same name in both lists
- General metrics such as `pgexporter_state` are always produced

**Examples:**
```
# Only collect database, lock and background writer metrics
[pgexporter]
collectors = db, locks, stat_bgwriter

# Collect everything except table bloat and pg_stat_statements
[pgexporter]
exclude_collectors = table_bloat, pg_stat_statements
```

# pgexporter_users configuration

The `pgexporter_users` configuration defines the users known to the system. This file is created and managed through
the `pgexporter-admin` tool.

The configuration is loaded from either the path specified by the `-u` flag or `/etc/pgexporter/pgexporter_users.conf`.

# pgexporter_admins configuration

The `pgexporter_admins` configuration defines the administrators known to the system. This file is created and managed through
the `pgexporter-admin` tool.

The configuration is loaded from either the path specified by the `-A` flag or `/etc/pgexporter/pgexporter_admins.conf`.

If pgexporter has both Transport Layer Security (TLS) and `management` enabled then `pgexporter-cli` can
connect with TLS using the files `~/.pgexporter/pgexporter.key` (must be 0600 permission),
`~/.pgexporter/pgexporter.crt` and `~/.pgexporter/root.crt`.

## Configuration Directory

You can specify a directory for all configuration files using the `-D` flag (or `--directory`).
Alternatively, you can set the `PGEXPORTER_CONFIG_DIR` environment variable to define the configuration directory.

**Behavior:**
- When the directory flag (`-D`) is set, pgexporter will look for all configuration files in the specified directory.
- If a required file is not found in the specified directory, pgexporter will look for it in its default location (e.g., `/etc/pgexporter/pgexporter.conf`).
- If the file is not found in either location:
  - If the file is mandatory, pgexporter will log an error and fail to start.
  - If the file is optional, pgexporter will log a warning and continue without it.
- All file lookup attempts and missing files are logged for troubleshooting.

**Precedence Rules:**
- Individual file flags (such as `-c`, `-u`, `-A`, etc.) always take precedence over the directory flag and environment variable for their respective files.
- The directory flag (`-D`) takes precedence over the environment variable (`PGEXPORTER_CONFIG_DIR`).
- If neither the directory flag nor individual file flags are set, pgexporter uses the default locations for all configuration files.

**Using the Environment Variable:**
1. Set the environment variable before starting pgexporter:
```bash
export PGEXPORTER_CONFIG_DIR=/path/to/config_dir
pgexporter -d
```

2. If both the environment variable and the `-D` flag are set, the flag takes precedence.

**Example:**
```bash
pgexporter -D /custom/config/dir -d
```
or
```bash
export PGEXPORTER_CONFIG_DIR=/custom/config/dir
pgexporter -d
```

Refer to logs for details about which configuration files were loaded and from which locations.

## Runtime Configuration Changes

The `conf set` command modifies runtime configuration values without requiring a restart for most parameters.

**Parameters that require a restart** when changed via `conf set`:
`host`, `metrics`, `management`, `console`, `history`, `bridge`, `bridge_json`,
`bridge_history`, `bridge_history_backend`, `bridge_history_postgresql_*`, `unix_socket_dir`, `pidfile`, `ev_backend`, `hugepage`, `tls`,
`log_type`, `metrics_cache_max_size`

For these structural parameters, `conf set` will validate the input and report
that a restart is required, but will **not** modify the running configuration.

The `conf reload` command will also reject structural parameter changes from the
configuration file and report that a restart is required.

See `CLI.md` for details on `conf set` and `conf reload` output messages.
