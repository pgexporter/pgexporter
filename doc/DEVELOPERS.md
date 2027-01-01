# Developer guide

## Install PostgreSQL

For RPM based distributions such as Fedora and RHEL you can add the
[PostgreSQL YUM repository](https://yum.postgresql.org/) and do the install via

**Fedora 41**

```sh
rpm -Uvh https://download.postgresql.org/pub/repos/yum/reporpms/F-41-x86_64/pgdg-redhat-repo-latest.noarch.rpm
```

**RHEL 9.x / Rocky Linux 9.x**

**x86_64**

```sh
dnf install https://dl.fedoraproject.org/pub/epel/epel-release-latest-9.noarch.rpm
rpm -Uvh https://download.postgresql.org/pub/repos/yum/reporpms/EL-9-x86_64/pgdg-redhat-repo-latest.noarch.rpm
dnf config-manager --set-enabled crb
```

**aarch64**

```sh
dnf install https://dl.fedoraproject.org/pub/epel/epel-release-latest-9.noarch.rpm
rpm -Uvh https://download.postgresql.org/pub/repos/yum/reporpms/EL-9-aarch64/pgdg-redhat-repo-latest.noarch.rpm
dnf config-manager --set-enabled crb
```

**PostgreSQL 17**

``` sh
dnf -qy module disable postgresql
dnf install -y postgresql17 postgresql17-server postgresql17-contrib postgresql17-libs postgresql17-devel
```

This will install PostgreSQL 17.

## Install pgexporter

### Pre-install

#### Basic dependencies

``` sh
dnf install git gcc clang clang-analyzer clang-tools-extra cmake make liburing-devel pkgconf openssl openssl-devel systemd systemd-devel libyaml libyaml-devel python3-docutils libatomic zlib zlib-devel libzstd libzstd-devel lz4 lz4-devel bzip2 bzip2-devel libasan libasan-static sqlite sqlite-devel
```

#### Generate user and developer guide

This process is optional. If you choose not to generate the PDF and HTML files, you can opt out of downloading these dependencies, and the process will automatically skip the generation.

1. Download dependencies

    ``` sh
    dnf install pandoc texlive-scheme-basic texlive-xetex
    ```

2. Download Eisvogel

    Use the command `pandoc --version` to locate the user data directory. On Fedora systems, this directory is typically located at `$HOME/.local/share/pandoc`.

    Download the `Eisvogel` template for `pandoc`, please visit the [pandoc-latex-template](https://github.com/Wandmalfarbe/pandoc-latex-template) repository. For a standard installation, you can follow the steps outlined below.

    ```sh
    wget https://github.com/Wandmalfarbe/pandoc-latex-template/releases/download/v3.5.1/Eisvogel-3.5.1.tar.gz
    tar -xzf Eisvogel-3.5.1.tar.gz
    mkdir -p ~/.local/share/pandoc/templates
    mv Eisvogel-3.5.1/eisvogel.latex ~/.local/share/pandoc/templates/
    ```

3. Add package for LaTeX

    Download the additional packages required for generating PDF and HTML files.

    ```sh
    dnf install 'tex(fvextra.sty)' 'tex(footnote.sty)' 'tex(footnotebackref.sty)' 'tex(pagecolor.sty)' 'tex(hardwrap.sty)' 'tex(mdframed.sty)' 'tex(sourcesans.sty)' 'tex(ly1enc.def)' 'tex(sourcecodepro.sty)' 'tex(titling.sty)' 'tex(csquotes.sty)' 'tex(zref-abspage.sty)' 'tex(needspace.sty)' 'tex(selnolig.sty)'
    ```

#### Generate API guide

This process is optional. If you choose not to generate the API HTML files, you can opt out of downloading these dependencies, and the process will automatically skip the generation.

Download dependencies

    ``` sh
    dnf install graphviz doxygen
    ```

#### Code Coverage

To enable code coverage:

- Build with **GCC** and **Debug** mode (`-DCMAKE_BUILD_TYPE=Debug`)
- Install both **gcov** (from GCC) and **gcovr**

Download dependencies

```sh
dnf install gcc gcovr
```
For more details and usage instructions, see [doc/manual/dev-05-code_covearge.md](manual/dev-05-code_covearge.md).

### Build

``` sh
cd /usr/local
git clone https://github.com/pgexporter/pgexporter.git
cd pgexporter
mkdir build
cd build
cmake -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Debug -DCMAKE_INSTALL_PREFIX=/usr/local ..
make
make install
```

This will install [**pgexporter**](https://github.com/pgexporter/pgexporter) in the `/usr/local` hierarchy with the debug profile.

### Check version

You can navigate to `build/src` and execute `./pgexporter -?` to make the call. Alternatively, you can install it into `/usr/local/` and call it directly using:

``` sh
pgexporter -?
```

If you see an error saying `error while loading shared libraries: libpgexporter.so.0: cannot open shared object` running the above command. you may need to locate where your `libpgexporter.so.0` is. It could be in `/usr/local/lib` or `/usr/local/lib64` depending on your environment. Add the corresponding directory into `/etc/ld.so.conf`.

To enable these directories, you would typically add the following lines in your `/etc/ld.so.conf` file:

``` sh
/usr/local/lib
/usr/local/lib64
```

Remember to run `ldconfig` to make the change effective.

## Setup pgexporter

Let's give it a try. The basic idea here is that we will use two users: one is `postgres`, which will run PostgreSQL, and one is [**pgexporter**](https://github.com/pgexporter/pgexporter), which will run [**pgexporter**](https://github.com/pgexporter/pgexporter) to do backup of PostgreSQL.

In many installations, there is already an operating system user named `postgres` that is used to run the PostgreSQL server. You can use the command

``` sh
getent passwd | grep postgres
```

to check if your OS has a user named postgres. If not use

``` sh
useradd -ms /bin/bash postgres
passwd postgres
```

If the postgres user already exists, don't forget to set its password for convenience.

### 1. postgres

Open a new window, switch to the `postgres` user. This section will always operate within this user space.

``` sh
sudo su -
su - postgres
```

#### Initialize cluster

If you use dnf to install your postgresql, chances are the binary file is in `/usr/bin/`

``` sh
export PATH=/usr/bin:$PATH
initdb /tmp/pgsql
```

#### Add access for users and a database

Add new lines to `/tmp/pgsql/pg_hba.conf`

``` ini
local   postgres        pgexporter                             scram-sha-256
host    postgres        pgexporter     127.0.0.1/32            scram-sha-256
host    postgres        pgexporter     ::1/128                 scram-sha-256
```

#### Set password_encryption

Set `password_encryption` value in `/tmp/pgsql/postgresql.conf` to be `scram-sha-256`

``` sh
password_encryption = scram-sha-256
```

Supported PostgreSQL versions (15 and later) default to `scram-sha-256` for `password_encryption`. **Note:** pgexporter does not support MD5 authentication. Set `password_encryption = scram-sha-256` in `postgresql.conf` and use `scram-sha-256` in `pg_hba.conf`.

#### Start PostgreSQL

``` sh
pg_ctl -D /tmp/pgsql/ start
```

Here, you may encounter issues such as the port being occupied or permission being denied. If you experience a failure, you can go to `/tmp/pgsql/log` to check the reason.

You can use

``` sh
pg_isready
```

to test

#### Add users and a database

``` sh
psql postgres
CREATE ROLE pgexporter WITH NOSUPERUSER NOCREATEDB NOCREATEROLE NOREPLICATION LOGIN PASSWORD 'secretpassword';
GRANT pg_monitor TO pgexporter;
\q
```

#### Verify access

For the user `pgexporter` (standard) use `secretpassword`

``` sh
psql -h localhost -p 5432 -U pgexporter postgres
\q
```

#### Add pgexporter user

``` sh
sudo su -
useradd -ms /bin/bash pgexporter
passwd pgexporter
exit
```

### 2. pgexporter

Open a new window, switch to the `pgexporter` user. This section will always operate within this user space.

``` sh
sudo su -
su - pgexporter
```

#### Create pgexporter configuration

Add the master key

``` sh
pgexporter-admin master-key
```

You have to choose a password for the master key and it must be at least 8 characters - remember it!

then create vault

``` sh
pgexporter-admin -f pgexporter_users.conf -U pgexporter -P secretpassword user add
``` 

Input the replication user and its password to grant [**pgexporter**](https://github.com/pgexporter/pgexporter) access to the database. Ensure that the information is correct.

Create the `pgexporter.conf` configuration file to use when running [**pgexporter**](https://github.com/pgexporter/pgexporter).

``` ini
cat > pgexporter.conf
[pgexporter]
host = *
metrics = 5002

log_type = file
log_level = info
log_path = /tmp/pgexporter.log

unix_socket_dir = /tmp/

[primary]
host = localhost
port = 5432
user = pgexporter
```

In our main section called `[pgexporter]` we setup [**pgexporter**](https://github.com/pgexporter/pgexporter) to listen on all network addresses. We will enable Prometheus metrics on port 5002.
Logging will be performed at `info` level and put in a file called `/tmp/pgexporter.log`. Last we specify the location of the `unix_socket_dir` used for management operations.

Next we create a section called `[primary]` which has the information about our PostgreSQL instance. In this case it is running on localhost on port 5432 and we will use the pgexporter user account to connect.

#### Start pgexporter

``` sh
pgexporter -c pgexporter.conf -u pgexporter_users.conf
```

#### Shutdown pgexporter

``` sh
pgexporter-cli -c pgexporter.conf shutdown
```

## Logging levels

| Level | Description |
| :------- | :------ |
| TRACE | Information for developers including values of variables |
| DEBUG | Higher level information for developers - typically about flow control and the value of key variables |
| INFO | A user command was successful or general health information about the system |
| WARN | A user command didn't complete correctly so attention is needed |
| ERROR | Something unexpected happened - try to give information to help identify the problem |
| FATAL | We can't recover - display as much information as we can about the problem and `exit(1)` |

## C programming

[**pgexporter**](https://github.com/pgexporter/pgexporter) is developed using the [C programming language](https://en.wikipedia.org/wiki/C_(programming_language)) so it is a good
idea to have some knowledge about the language before you begin to make changes.

There are books like,

* [C in a Nutshell](https://www.oreilly.com/library/view/c-in-a/9781491924174/)
* [21st Century C](https://www.oreilly.com/library/view/21st-century-c/9781491904428/)

that can help you

### Debugging

In order to debug problems in your code you can use [gdb](https://www.sourceware.org/gdb/), or add extra logging using
the `pgexporter_log_XYZ()` API

### Core APIs
You may find [core APIs](https://github.com/pgexporter/pgexporter/blob/main/doc/manual/dev-06-core_api.md) quite useful. Try
not to reinvent the wheels, unless for a good reason.

## Testing

[**pgexporter**](https://github.com/pgexporter/pgexporter) has a test suite that uses containerized PostgreSQL (15 to 19, default 19) for testing.
See [TEST.md](TEST.md) for detailed information on running tests, adding test cases, and understanding the test infrastructure.

It is recommended that you **ALWAYS** run tests before raising a pull request.

## Basic git guide

Here are some links that will help you

* [How to Squash Commits in Git](https://www.git-tower.com/learn/git/faq/git-squash)
* [ProGit book](https://github.com/progit/progit2/releases)

### Start by forking the repository

This is done by the "Fork" button on GitHub.

### Clone your repository locally

This is done by

```sh
git clone git@github.com:<username>/pgexporter.git
```

### Add upstream

Do

```sh
cd pgexporter
git remote add upstream https://github.com/pgexporter/pgexporter.git
```

### Claim an issue

Contributors must ask in the issue and wait until it is assigned or explicitly approved by a committer before creating a work branch or starting work. Pull requests opened without following this process will be put on "Hold".

### Do a work branch

```sh
git checkout -b mywork main
```

### Make the changes

Remember to verify the compile and execution of the code. If you change code or tests, format with `./clang-format.sh` and run tests locally before opening a pull request. Also follow the [Policy and guidelines for using AI](../CONTRIBUTING.md#policy-and-guidelines-for-using-ai).

### Editing Queries and Metrics

When modifying queries or metrics in `src/include/internal.h`:

1. Make your changes to `src/include/internal.h`
2. Regenerate the contrib files:
   ```bash
   make generate-contrib
   ```
   Or from the repo root:
   ```bash
   python3 scripts/generate_contrib.py --internal-h src/include/internal.h
   ```
3. Commit both `src/include/internal.h` and the regenerated `contrib/yaml/*.yaml` and `contrib/json/*.json` files together

The generator parses `internal.h` (the single source of truth), validates schemas, and outputs YAML and JSON for PostgreSQL 15–19. Manual edits to contrib files will be detected and rejected by the CI drift check.

### AUTHORS

Remember to add your name to

```
AUTHORS
doc/manual/en/97-acknowledgement.md
```

in your first pull request

### Multiple commits

If you have multiple commits on your branch then squash them

``` sh
git rebase -i HEAD~2
```

for example. It is `p` for the first one, then `s` for the rest

### Rebase

Always rebase

``` sh
git fetch upstream
git rebase -i upstream/main
```

### Force push

When you are done with your changes force push your branch

``` sh
git push -f origin mywork
```

and then create a pull requests for it

### Repeat

Based on feedback keep making changes, squashing, rebasing and force pushing. If any CI check fails on your pull request, inspect the failure and fix it without waiting for someone to tell you.

### PTAL

When you are working on a change put it into Draft mode, so we know that you are not
happy with it yet.

Please, send a PTAL to the Committer that were assigned to you once you think that
your change is complete. And, of course, take it out of Draft mode.

### Undo

Normally you can reset to an earlier commit using `git reset <commit hash> --hard`.
But if you accidentally squashed two or more commits, and you want to undo that,
you need to know where to reset to, and the commit seems to have lost after you rebased.

But they are not actually lost - using `git reflog`, you can find every commit the HEAD pointer
has ever pointed to. Find the commit you want to reset to, and do `git reset --hard`.
