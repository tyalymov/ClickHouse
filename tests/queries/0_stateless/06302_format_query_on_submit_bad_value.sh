#!/usr/bin/env bash

CUR_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=../shell_config.sh
. "$CUR_DIR"/../shell_config.sh

$CLICKHOUSE_CLIENT --format-query-on-submit maybe -q 'SELECT 1' 2>&1 | grep -o BAD_ARGUMENTS
$CLICKHOUSE_LOCAL --format-query-on-submit maybe -q 'SELECT 1' 2>&1 | grep -o BAD_ARGUMENTS
