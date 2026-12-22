#!/bin/bash
#
# Copyright (C) 2025 The pgexporter community
#
# Redistribution and use in source and binary forms, with or without modification,
# are permitted provided that the following conditions are met:
#
# 1. Redistributions of source code must retain the above copyright notice, this list
# of conditions and the following disclaimer.
#
# 2. Redistributions in binary form must reproduce the above copyright notice, this
# list of conditions and the following disclaimer in the documentation and/or other
# materials provided with the distribution.
#
# 3. Neither the name of the copyright holder nor the names of its contributors may
# be used to endorse or promote products derived from this software without specific
# prior written permission.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY
# EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
# OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL
# THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
# SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
# OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
# HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
# TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
# SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
#
set -eo pipefail

# Variables
PG_VERSION="${TEST_PG_VERSION:-19}"
export TEST_PG_VERSION="$PG_VERSION"
IMAGE_NAME="pgexporter-test-postgresql${PG_VERSION}-rocky10"
CONTAINER_NAME="pgexporter-test-postgresql${PG_VERSION}"

SCRIPT_DIR="$(realpath "$(dirname "${BASH_SOURCE[0]}")")"
PROJECT_DIRECTORY=$(realpath "$SCRIPT_DIR/..")
EXECUTABLE_DIRECTORY=$PROJECT_DIRECTORY/build/src
TEST_DIRECTORY=$PROJECT_DIRECTORY/build/test
TEST_PG_DIRECTORY="$PROJECT_DIRECTORY/test/postgresql/src/postgresql${PG_VERSION}"

if [[ ! "$PG_VERSION" =~ ^[0-9]+$ ]] || [[ ! -d "$TEST_PG_DIRECTORY" ]]; then
  echo "TEST_PG_VERSION=$PG_VERSION has no test image in test/postgresql/src/"
  echo "Available versions: $(ls -d "$PROJECT_DIRECTORY"/test/postgresql/src/postgresql* | sed 's/.*postgresql//' | sort -n | tr '\n' ' ')"
  exit 1
fi

PGEXPORTER_ROOT_DIR="/tmp/pgexporter-test"
BASE_DIR="$PGEXPORTER_ROOT_DIR/base"
COVERAGE_DIR="$PGEXPORTER_ROOT_DIR/coverage"
LOG_DIR="$PGEXPORTER_ROOT_DIR/log"
PG_LOG_DIR="$PGEXPORTER_ROOT_DIR/pg_log"

# BASE DIR holds all the run time data
CONFIGURATION_DIRECTORY=$BASE_DIR/conf
PGCONF_DIRECTORY=$BASE_DIR/pg_conf
PGDATA_DIR="$PGEXPORTER_ROOT_DIR/postgresql"

PG_DATABASE=postgres
PG_USER_NAME=pgexporter
PG_USER_PASSWORD=pgexporter
PG_HISTORY_DATABASE=pgexporter_history
USER=$(whoami)
MODE="dev"
PORT=6432

# Root-aware sudo: empty when root (CI), 'sudo' when non-root (local dev)
if [ "$(id -u)" -eq 0 ]; then
  SUDO=""
else
  SUDO="sudo"
fi

# Lazy container engine detection (not needed in CI mode)
CONTAINER_ENGINE=""
detect_container_engine() {
  if [ -n "$CONTAINER_ENGINE" ]; then
    return
  fi
  if command -v podman &> /dev/null; then
    CONTAINER_ENGINE="podman"
  elif command -v docker &> /dev/null; then
    CONTAINER_ENGINE="$SUDO docker"
  else
    echo "Neither Docker nor Podman is installed. Please install one to proceed."
    exit 1
  fi
}

if [ -n "$PGEXPORTER_TEST_PORT" ]; then
    PORT=$PGEXPORTER_TEST_PORT
fi
echo "Container port is set to: $PORT"

cleanup() {
   echo "Clean up"
   set +e
   echo "Shutdown pgexporter"
   if [[ -f "/tmp/pgexporter.localhost.pid" ]]; then
     if [[ -f "$CONFIGURATION_DIRECTORY/pgexporter.conf" ]]; then
       $EXECUTABLE_DIRECTORY/pgexporter-cli -c $CONFIGURATION_DIRECTORY/pgexporter.conf shutdown
       sleep 5
     fi
     if [[ -f "/tmp/pgexporter.localhost.pid" ]]; then
       echo "Force stop pgexporter"
       kill -9 $(pgrep pgexporter) 2>/dev/null || true
       rm -f "/tmp/pgexporter.localhost.pid"
     fi
   fi

   echo "Cleaning up shared memory segments"
   ipcs -m 2>/dev/null | awk '/^0x0/ {print $2}' | xargs -r -I {} ipcrm -m {} 2>/dev/null || true

   echo "Clean Test Resources"
   if [[ -d $PGEXPORTER_ROOT_DIR ]]; then
      if [[ -d $BASE_DIR ]]; then
        rm -Rf "$BASE_DIR"
      fi

      if ls "$COVERAGE_DIR"/*-*.profraw >/dev/null 2>&1; then
       echo "Generating coverage report, expect error when the binary is not covered at all"
       llvm-profdata merge -sparse $COVERAGE_DIR/*-*.profraw -o $COVERAGE_DIR/coverage.profdata

       if [[ -f "$EXECUTABLE_DIRECTORY/libpgexporter.so" ]]; then
           BIN_PATH="$EXECUTABLE_DIRECTORY"
       elif [[ -f "$EXECUTABLE_DIRECTORY/pgexporter/libpgexporter.so" ]]; then
           BIN_PATH="$EXECUTABLE_DIRECTORY/pgexporter"
       else
           echo "ERROR: Could not find libpgexporter.so in $EXECUTABLE_DIRECTORY or subdirectory."
           ls -R "$EXECUTABLE_DIRECTORY" # Debug: list files to see where they are
           exit 1
       fi

       echo "Generating $COVERAGE_DIR/coverage-report-libpgexporter.txt"
       llvm-cov report "$BIN_PATH/libpgexporter.so" \
         --instr-profile=$COVERAGE_DIR/coverage.profdata \
         --format=text > $COVERAGE_DIR/coverage-report-libpgexporter.txt 2>&1
       echo "Generating $COVERAGE_DIR/coverage-report-pgexporter.txt"
       llvm-cov report "$BIN_PATH/pgexporter" \
         --instr-profile=$COVERAGE_DIR/coverage.profdata \
         --format=text > $COVERAGE_DIR/coverage-report-pgexporter.txt 2>&1
      echo "Generating $COVERAGE_DIR/coverage-report-pgexporter-cli.txt"
       llvm-cov report "$BIN_PATH/pgexporter-cli" \
         --instr-profile=$COVERAGE_DIR/coverage.profdata \
         --format=text > $COVERAGE_DIR/coverage-report-pgexporter-cli.txt 2>&1
      echo "Generating $COVERAGE_DIR/coverage-report-pgexporter-admin.txt"
       llvm-cov report "$BIN_PATH/pgexporter-admin" \
         --instr-profile=$COVERAGE_DIR/coverage.profdata \
         --format=text > $COVERAGE_DIR/coverage-report-pgexporter-admin.txt 2>&1

      echo "Generating $COVERAGE_DIR/coverage-libpgexporter.txt"
      llvm-cov show "$BIN_PATH/libpgexporter.so" \
        --instr-profile=$COVERAGE_DIR/coverage.profdata \
        --format=text > $COVERAGE_DIR/coverage-libpgexporter.txt 2>/dev/null || true

      echo "Generating $COVERAGE_DIR/coverage-pgexporter.txt"
      llvm-cov show "$BIN_PATH/pgexporter" \
        --instr-profile=$COVERAGE_DIR/coverage.profdata \
        --format=text > $COVERAGE_DIR/coverage-pgexporter.txt 2>/dev/null || true

      echo "Generating $COVERAGE_DIR/coverage-pgexporter-cli.txt"
      llvm-cov show "$BIN_PATH/pgexporter-cli" \
        --instr-profile=$COVERAGE_DIR/coverage.profdata \
        --format=text > $COVERAGE_DIR/coverage-pgexporter-cli.txt 2>/dev/null || true

      echo "Generating $COVERAGE_DIR/coverage-pgexporter-admin.txt"
      llvm-cov show "$BIN_PATH/pgexporter-admin" \
        --instr-profile=$COVERAGE_DIR/coverage.profdata \
        --format=text > $COVERAGE_DIR/coverage-pgexporter-admin.txt 2>/dev/null || true

       echo "Coverage --> $COVERAGE_DIR"
     fi
     echo "Logs --> $LOG_DIR, $PG_LOG_DIR"
   else
     echo "$PGEXPORTER_ROOT_DIR not present ... ok"
   fi

   if [[ $MODE != "ci" ]]; then
     echo "Removing postgres $PG_VERSION container"
     remove_postgresql_container
   fi

   echo "Unsetting environment variables"
   unset_pgexporter_test_variables

   set -e
}

build_postgresql_image() {
  echo "Building the PostgreSQL $PG_VERSION image $IMAGE_NAME"
  CUR_DIR=$(pwd)
  cd $TEST_PG_DIRECTORY
  set +e
  make clean
  set -e
  make build
  cd $CUR_DIR
}

cleanup_postgresql_image() {
  set +e
  echo "Cleanup of the PostgreSQL $PG_VERSION image $IMAGE_NAME"
  CUR_DIR=$(pwd)
  cd $TEST_PG_DIRECTORY
  make clean
  cd $CUR_DIR
  set -e
}

start_postgresql_container() {
  # Use the correct image name (Podman adds localhost/ prefix)
  local ACTUAL_IMAGE=$IMAGE_NAME
  if ! $CONTAINER_ENGINE image inspect "$IMAGE_NAME" >/dev/null 2>&1; then
    if $CONTAINER_ENGINE image inspect "localhost/$IMAGE_NAME" >/dev/null 2>&1; then
      ACTUAL_IMAGE="localhost/$IMAGE_NAME"
    fi
  fi

  if port_in_use $PORT; then
    local free_port
    free_port=$(find_free_port $((PORT + 1)))
    echo "Port $PORT is already in use; using port $free_port instead"
    PORT=$free_port
  fi

  $CONTAINER_ENGINE run -p $PORT:5432 -v "$PG_LOG_DIR:/pglog:z" -v "$PGCONF_DIRECTORY:/conf:z"\
  --name $CONTAINER_NAME -d \
  -e PG_DATABASE=$PG_DATABASE \
  -e PG_USER_NAME=$PG_USER_NAME \
  -e PG_USER_PASSWORD=$PG_USER_PASSWORD \
  -e PG_LOG_LEVEL=debug5 \
  $ACTUAL_IMAGE

  echo "Checking PostgreSQL $PG_VERSION container readiness"
  sleep 3
  if $CONTAINER_ENGINE exec $CONTAINER_NAME /usr/pgsql-$PG_VERSION/bin/pg_isready -h localhost -p 5432 >/dev/null 2>&1; then
    echo "PostgreSQL $PG_VERSION is ready!"
  else
    echo "Wait for 10 seconds and retry"
    sleep 10
    if $CONTAINER_ENGINE exec $CONTAINER_NAME /usr/pgsql-$PG_VERSION/bin/pg_isready -h localhost -p 5432 >/dev/null 2>&1; then
      echo "PostgreSQL $PG_VERSION is ready!"
    else
      echo "Printing container logs..."
      $CONTAINER_ENGINE logs $CONTAINER_NAME
      echo ""
      echo "PostgreSQL $PG_VERSION is not ready, exiting"
      cleanup_postgresql_image
      exit 1
    fi
  fi
}

remove_postgresql_container() {
  $CONTAINER_ENGINE stop $CONTAINER_NAME 2>/dev/null || true
  $CONTAINER_ENGINE rm -f $CONTAINER_NAME 2>/dev/null || true
}

port_in_use() {
  local p=$1
  if command -v ss >/dev/null 2>&1; then
    ss -tlnp 2>/dev/null | grep -q ":$p "
  else
    lsof -nP -iTCP:"$p" -sTCP:LISTEN >/dev/null 2>&1
  fi
}

find_free_port() {
  local p=$1
  while port_in_use $p; do
    p=$((p + 1))
  done
  echo $p
}

start_local_postgresql() {
  local pg_log_file="$PG_LOG_DIR/logfile"

  echo "Initializing local PostgreSQL $PG_VERSION cluster"
  rm -Rf "$PGDATA_DIR"
  mkdir -p "$PGDATA_DIR"

  initdb -D "$PGDATA_DIR" -k >/dev/null

  cp "$PGCONF_DIRECTORY/postgresql.conf" "$PGDATA_DIR/postgresql.conf"
  cp "$PGCONF_DIRECTORY/pg_hba.conf" "$PGDATA_DIR/pg_hba.conf"

  sed -i "s/PG_MAX_CONNECTIONS/${PG_MAX_CONNECTIONS:-100}/g" "$PGDATA_DIR/postgresql.conf"
  sed -i "s/PG_SHARED_BUFFERS/${PG_SHARED_BUFFERS:-256MB}/g" "$PGDATA_DIR/postgresql.conf"
  sed -i "s/PG_WORK_MEM/${PG_WORK_MEM:-4MB}/g" "$PGDATA_DIR/postgresql.conf"
  sed -i "s/PG_MAX_PARALLEL_WORKERS/${PG_MAX_PARALLEL_WORKERS:-8}/g" "$PGDATA_DIR/postgresql.conf"
  sed -i "s/PG_EFFECTIVE_CACHE_SIZE/${PG_EFFECTIVE_CACHE_SIZE:-4GB}/g" "$PGDATA_DIR/postgresql.conf"
  sed -i "s/PG_MAX_WAL_SIZE/${PG_MAX_WAL_SIZE:-1GB}/g" "$PGDATA_DIR/postgresql.conf"
  sed -i "s/PG_LOG_LEVEL/${PG_LOG_LEVEL:-debug5}/g" "$PGDATA_DIR/postgresql.conf"
  sed -i "s/^port = .*/port = $PORT/" "$PGDATA_DIR/postgresql.conf"
  sed -i "s|log_directory = '/pglog'|log_directory = '$PG_LOG_DIR'|" "$PGDATA_DIR/postgresql.conf"

  sed -i "s/PG_DATABASE/$PG_DATABASE/g" "$PGDATA_DIR/pg_hba.conf"
  sed -i "s/PG_USER_NAME/$PG_USER_NAME/g" "$PGDATA_DIR/pg_hba.conf"

  touch "$pg_log_file"

  echo "Starting local PostgreSQL $PG_VERSION"
  pg_ctl -D "$PGDATA_DIR" -l "$pg_log_file" start >/dev/null

  for i in {1..10}; do
    if pg_isready -h localhost -p "$PORT" >/dev/null 2>&1; then
      echo "Local PostgreSQL $PG_VERSION is ready!"
      break
    fi
    if [[ $i -eq 10 ]]; then
      echo "PostgreSQL $PG_VERSION is not ready, printing logs"
      cat "$pg_log_file"
      exit 1
    fi
    sleep 1
  done

  psql -q -h /tmp -p "$PORT" -U "$USER" -d postgres -c "CREATE ROLE $PG_USER_NAME WITH LOGIN PASSWORD '$PG_USER_PASSWORD'" >/dev/null
  psql -q -h /tmp -p "$PORT" -U "$USER" -d postgres -c "GRANT pg_monitor TO $PG_USER_NAME" >/dev/null
  psql -q -h /tmp -p "$PORT" -U "$USER" -d postgres -c "CREATE DATABASE $PG_HISTORY_DATABASE WITH OWNER $PG_USER_NAME TEMPLATE template0 ENCODING UTF8" >/dev/null
  psql -q -h /tmp -p "$PORT" -U "$USER" -d postgres -c "CREATE EXTENSION IF NOT EXISTS pg_stat_statements" >/dev/null
}


pgexporter_initialize_configuration() {
   touch $CONFIGURATION_DIRECTORY/pgexporter.conf $CONFIGURATION_DIRECTORY/pgexporter_users.conf
   echo "Creating pgexporter.conf and pgexporter_users.conf inside $CONFIGURATION_DIRECTORY ... ok"
   cat <<EOF >$CONFIGURATION_DIRECTORY/pgexporter.conf
[pgexporter]
host = localhost
metrics = 5002
metrics_cache_max_age = 60s
metrics_cache_max_size = 1M
bridge = 5003
bridge_endpoints = localhost:5002

log_type = file
log_level = debug5
log_path = $LOG_DIR/pgexporter.log

unix_socket_dir = /tmp/
pidfile = /tmp/pgexporter.localhost.pid

[primary]
host = localhost
port = $PORT
user = $PG_USER_NAME
EOF
   echo "Add test configuration to pgexporter.conf ... ok"
   if [[ ! -e $HOME/.pgexporter/master.key ]]; then
     $EXECUTABLE_DIRECTORY/pgexporter-admin master-key -P $PG_USER_PASSWORD
   fi
   $EXECUTABLE_DIRECTORY/pgexporter-admin -f $CONFIGURATION_DIRECTORY/pgexporter_users.conf -U $PG_USER_NAME -P $PG_USER_PASSWORD user add
   echo "Add user $PG_USER_NAME to pgexporter_users.conf file ... ok"
   $EXECUTABLE_DIRECTORY/pgexporter-admin -f $CONFIGURATION_DIRECTORY/pgexporter_history.conf -U $PG_USER_NAME -P $PG_USER_PASSWORD user add
   echo "Add user $PG_USER_NAME to pgexporter_history.conf file ... ok"
   echo ""
}

export_pgexporter_test_variables() {
  echo "export TEST_PG_VERSION=$PG_VERSION"
  export TEST_PG_VERSION=$PG_VERSION

  echo "export PGEXPORTER_TEST_BASE_DIR=$BASE_DIR"
  export PGEXPORTER_TEST_BASE_DIR=$BASE_DIR

  echo "export PGEXPORTER_TEST_CONF=$CONFIGURATION_DIRECTORY/pgexporter.conf"
  export PGEXPORTER_TEST_CONF=$CONFIGURATION_DIRECTORY/pgexporter.conf

  echo "export PGEXPORTER_TEST_USER_CONF=$CONFIGURATION_DIRECTORY/pgexporter_users.conf"
  export PGEXPORTER_TEST_USER_CONF=$CONFIGURATION_DIRECTORY/pgexporter_users.conf

  echo "export PGEXPORTER_TEST_BIN=$EXECUTABLE_DIRECTORY"
  export PGEXPORTER_TEST_BIN=$EXECUTABLE_DIRECTORY
}

unset_pgexporter_test_variables() {
  unset TEST_PG_VERSION
  unset PGEXPORTER_TEST_BASE_DIR
  unset PGEXPORTER_TEST_CONF
  unset PGEXPORTER_TEST_USER_CONF
  unset PGEXPORTER_TEST_BIN
  unset LLVM_PROFILE_FILE
  unset CC
}

execute_testcases() {
   echo "Execute MCTF Testcases"
   set +e

   echo "Clean up any existing pgexporter processes"
   if [[ -f "/tmp/pgexporter.localhost.pid" ]]; then
      $EXECUTABLE_DIRECTORY/pgexporter-cli -c $CONFIGURATION_DIRECTORY/pgexporter.conf shutdown 2>/dev/null || true
      sleep 3
   fi
   pkill -9 -f "${EXECUTABLE_DIRECTORY}/pgexporter" 2>/dev/null || true
   pkill -9 -f "${EXECUTABLE_DIRECTORY}/pgexporter-cli" 2>/dev/null || true
   sleep 2
   rm -f "/tmp/pgexporter.localhost.pid"

   echo "Cleaning up shared memory segments"
   ipcs -m 2>/dev/null | awk '/^0x0/ {print $2}' | xargs -r -I {} ipcrm -m {} 2>/dev/null || true
   sleep 1

   echo "Removing stale pgexporter lock files"
   rm -f /tmp/pgexporter.*.lock

   if command -v fuser >/dev/null 2>&1; then
      echo "Freeing test ports 5002 and 5003"
      fuser -k 5002/tcp 5003/tcp >/dev/null 2>&1 || true
      sleep 2
   fi
   for i in {1..10}; do
      if ! port_in_use 5002; then
         break
      fi
      if [[ $i -eq 10 ]]; then
         echo "Port 5002 still in use after cleanup"
         exit 1
      fi
      sleep 1
   done

   echo "Starting pgexporter server in daemon mode"
   $EXECUTABLE_DIRECTORY/pgexporter -c $CONFIGURATION_DIRECTORY/pgexporter.conf -u $CONFIGURATION_DIRECTORY/pgexporter_users.conf -d
   echo "Wait for pgexporter to be ready"
   sleep 10

   for i in {1..5}; do
      if [[ -f "/tmp/pgexporter.localhost.pid" ]]; then
         if $EXECUTABLE_DIRECTORY/pgexporter-cli -c $CONFIGURATION_DIRECTORY/pgexporter.conf status >/dev/null 2>&1; then
            echo "pgexporter server started ... ok"
            break
         fi
      fi
      if [[ $i -eq 5 ]]; then
         echo "pgexporter server not started ... not ok"
         echo "Checking logs:"
         tail -20 $LOG_DIR/pgexporter.log 2>/dev/null || echo "Log file not found"
         exit 1
      fi
      sleep 2
   done

   echo "Start running MCTF tests"
   # Run tests from the project root
   cd "$PROJECT_DIRECTORY"
   if [[ -f "$TEST_DIRECTORY/pgexporter-test" ]]; then
      TEST_FILTER_ARGS=()
      if [[ -n "${TEST_FILTER:-}" ]]; then
         TEST_FILTER_ARGS=(-t "$TEST_FILTER")
      elif [[ -n "${MODULE_FILTER:-}" ]]; then
         TEST_FILTER_ARGS=(-m "$MODULE_FILTER")
      fi
      $TEST_DIRECTORY/pgexporter-test "${TEST_FILTER_ARGS[@]}"
      if [[ $? -ne 0 ]]; then
         exit 1
      fi
   else
      echo "Test binary not found: $TEST_DIRECTORY/pgexporter-test"
      echo "Please build the project first"
      exit 1
   fi
   set -e
}

usage() {
   echo "Usage: $0 [options] [sub-command]"
   echo "Subcommands:"
   echo " build       Set up environment (image, build, PostgreSQL, pgexporter) without running tests"
   echo " clean       Clean up test suite environment and remove PostgreSQL image"
   echo " setup       Install dependencies and build PostgreSQL image"
   echo " ci          Run full test suite in CI mode (local PostgreSQL)"
   echo "Options (run tests with optional filter; default is full suite):"
   echo " -t, --test NAME     Run only tests matching NAME"
   echo " -m, --module NAME   Run all tests in module NAME"
   echo "Note: TEST_PG_VERSION selects the PostgreSQL version (15, 16, 17, 18 or 19; default 19)"
   echo "Examples:"
   echo "  $0                  Run full test suite"
   echo "  $0 build            Set up environment only; then run e.g. $0 -t test_cli_ping"
   echo "  $0 -t test_cli_ping Run test matching 'test_cli_ping'"
   echo "  $0 -m cli           Run all tests in module 'cli'"
   exit 1
}

# Returns 0 if pgexporter needs to be (re)compiled, 1 otherwise.
# A (re)compile is needed when a binary is missing, or when any tracked
# source file is newer than the built binaries.
need_compile() {
  if [[ ! -f "$TEST_DIRECTORY/pgexporter-test" ]] || [[ ! -f "$EXECUTABLE_DIRECTORY/pgexporter" ]]; then
    return 0
  fi
  local bin
  for bin in "$EXECUTABLE_DIRECTORY/pgexporter" "$TEST_DIRECTORY/pgexporter-test"; do
    if [[ -n "$(find "$PROJECT_DIRECTORY/src" "$PROJECT_DIRECTORY/test" "$PROJECT_DIRECTORY/cmake" \
                  "$PROJECT_DIRECTORY/CMakeLists.txt" \
                  \( -name '*.c' -o -name '*.h' -o -name 'CMakeLists.txt' -o -name '*.cmake' \) \
                  -newer "$bin" -print -quit 2>/dev/null)" ]]; then
      return 0
    fi
  done
  return 1
}

need_build() {
  if [[ ! -f "$TEST_DIRECTORY/pgexporter-test" ]] || [[ ! -f "$EXECUTABLE_DIRECTORY/pgexporter" ]]; then
    return 1
  fi
  if [[ $MODE != "ci" ]]; then
    if ! $CONTAINER_ENGINE image inspect "$IMAGE_NAME" >/dev/null 2>&1 && \
       ! $CONTAINER_ENGINE image inspect "localhost/$IMAGE_NAME" >/dev/null 2>&1; then
      return 1
    fi
    if ! $CONTAINER_ENGINE ps --format '{{.Names}}' 2>/dev/null | grep -qx "$CONTAINER_NAME"; then
      return 1
    fi
  fi
  if [[ ! -d "$PGEXPORTER_ROOT_DIR" ]] || [[ ! -f "$CONFIGURATION_DIRECTORY/pgexporter.conf" ]]; then
    return 1
  fi
  return 0
}

do_setup() {
  echo "Preparing the pgexporter directory"
  export LLVM_PROFILE_FILE="${LLVM_PROFILE_FILE:-$COVERAGE_DIR/coverage-%p-%m.profraw}"
  rm -Rf "$PGEXPORTER_ROOT_DIR"
  mkdir -p "$PGEXPORTER_ROOT_DIR"
  mkdir -p "$LOG_DIR" "$PG_LOG_DIR" "$COVERAGE_DIR" "$BASE_DIR"
  mkdir -p "$CONFIGURATION_DIRECTORY" "$PGCONF_DIRECTORY"
  cp -R $TEST_PG_DIRECTORY/conf/* $PGCONF_DIRECTORY/
  mkdir -p "$BASE_DIR/test/conf"
  cp -R "$PROJECT_DIRECTORY/test/conf/"* "$BASE_DIR/test/conf/"
  chmod -R 777 $PG_LOG_DIR
  chmod -R 777 $PGCONF_DIRECTORY

  if [[ $MODE != "ci" ]]; then
    echo "Building PostgreSQL $PG_VERSION image if necessary"
    if $CONTAINER_ENGINE image inspect "$IMAGE_NAME" >/dev/null 2>&1 || \
       $CONTAINER_ENGINE image inspect "localhost/$IMAGE_NAME" >/dev/null 2>&1; then
      echo "Image $IMAGE_NAME exists, skip building"
    else
      echo "Image $IMAGE_NAME does not exist, building now..."
      build_postgresql_image
      if $CONTAINER_ENGINE image inspect "$IMAGE_NAME" >/dev/null 2>&1 || \
         $CONTAINER_ENGINE image inspect "localhost/$IMAGE_NAME" >/dev/null 2>&1; then
        echo "Image built successfully"
      else
        echo "ERROR: Failed to build PostgreSQL image"
        exit 1
      fi
    fi
  fi

  if need_compile; then
    echo "Building pgexporter (binaries missing or sources changed)"
    mkdir -p "$PROJECT_DIRECTORY/build"
    cd "$PROJECT_DIRECTORY/build"
    export CC=$(which clang)
    cmake -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Debug ..
    make -j$(nproc)
    cd ..
  else
    echo "pgexporter binaries up to date, skipping build"
  fi

  if [[ $MODE == "ci" ]]; then
    echo "Start local PostgreSQL $PG_VERSION"
    start_local_postgresql
  else
    echo "Start PostgreSQL $PG_VERSION container"
    start_postgresql_container
  fi

  echo "Initialize pgexporter"
  pgexporter_initialize_configuration

  export_pgexporter_test_variables
}

run_tests() {
  if ! need_build; then
    do_setup
  else
    # Double-check: binaries and config must exist (cleanup removes BASE_DIR/conf, so config can be missing)
    if [[ ! -f "$EXECUTABLE_DIRECTORY/pgexporter" ]] || [[ ! -f "$TEST_DIRECTORY/pgexporter-test" ]] \
    || [[ ! -f "$CONFIGURATION_DIRECTORY/pgexporter.conf" ]] || need_compile; then
      echo "Environment incomplete or sources changed, running build"
      do_setup
    else
      echo "Environment already ready, skipping build"
    fi
  fi
  execute_testcases
}

TEST_FILTER=""
MODULE_FILTER=""
SUBCOMMAND=""
while [[ $# -gt 0 ]]; do
   case "$1" in
      -t|--test)
         [[ -n "$MODULE_FILTER" ]] && { echo "Error: Cannot specify both -t and -m options"; usage; }
         shift
         [[ $# -eq 0 ]] && { echo "Error: -t/--test requires NAME"; usage; }
         TEST_FILTER="$1"
         shift
         ;;
      -m|--module)
         [[ -n "$TEST_FILTER" ]] && { echo "Error: Cannot specify both -t and -m options"; usage; }
         shift
         [[ $# -eq 0 ]] && { echo "Error: -m/--module requires NAME"; usage; }
         MODULE_FILTER="$1"
         shift
         ;;
      build)
         [[ -n "$SUBCOMMAND" ]] && usage
         SUBCOMMAND="build"
         shift
         ;;
      setup)
         [[ -n "$SUBCOMMAND" ]] && usage
         SUBCOMMAND="setup"
         shift
         ;;
      clean)
         [[ -n "$SUBCOMMAND" ]] && usage
         SUBCOMMAND="clean"
         shift
         ;;
      ci)
         [[ -n "$SUBCOMMAND" ]] && usage
         SUBCOMMAND="ci"
         shift
         ;;
      -h|--help)
         usage
         ;;
      -*)
         echo "Invalid option: $1"
         usage
         ;;
      *)
         echo "Invalid parameter: $1"
         usage
         ;;
   esac
done

if [[ "$SUBCOMMAND" == "build" ]]; then
   detect_container_engine
   do_setup
   exit 0
fi
if [[ "$SUBCOMMAND" == "setup" ]]; then
   detect_container_engine
   build_postgresql_image
   $SUDO dnf install -y \
      clang \
      clang-analyzer \
      cmake \
      make \
      liburing-devel \
      pkgconf-pkg-config \
      openssl openssl-devel \
      systemd systemd-devel \
      llvm
   exit 0
fi
if [[ "$SUBCOMMAND" == "clean" ]]; then
   detect_container_engine
   rm -Rf $COVERAGE_DIR
   cleanup
   cleanup_postgresql_image
   rm -Rf $PGEXPORTER_ROOT_DIR
   exit 0
fi
if [[ "$SUBCOMMAND" == "ci" ]]; then
   MODE="ci"
   PORT=5432
   trap cleanup EXIT SIGINT
   run_tests
   exit 0
fi
detect_container_engine
trap cleanup EXIT SIGINT
run_tests
