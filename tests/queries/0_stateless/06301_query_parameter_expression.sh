#!/usr/bin/env bash

CUR_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=../shell_config.sh
. "$CUR_DIR"/../shell_config.sh

$CLICKHOUSE_CLIENT --param_e='number * 2' -q 'SELECT {e:Expression} FROM numbers(3)'
$CLICKHOUSE_CLIENT --param_e="'a\\'b'" -q 'SELECT {e:Expression}'
$CLICKHOUSE_CLIENT --param_e=$'1\n+ 1' -q 'SELECT {e:Expression}'

${CLICKHOUSE_CURL} -sS "${CLICKHOUSE_URL}&param_e=number%20*%202" -d 'SELECT {e:Expression} FROM numbers(3)'
${CLICKHOUSE_CURL} -sS "${CLICKHOUSE_URL}&param_c=1%20OR%201" -d 'SELECT 0 AND {c:Expression}'
${CLICKHOUSE_CURL} -sS -o /dev/null -w '%{http_code}\n' "${CLICKHOUSE_URL}&param_e=1%3B%20DROP%20TABLE%20t" -d 'SELECT {e:Expression}'
${CLICKHOUSE_CURL} -sS "${CLICKHOUSE_URL}&param_e=1%3B%20DROP%20TABLE%20t" -d 'SELECT {e:Expression}' | grep -o -m1 SYNTAX_ERROR

deep=$(printf '(%.0s' {1..40})1$(printf ')%.0s' {1..40})
$CLICKHOUSE_CLIENT --param_e="$deep" -q 'SELECT {e:Expression}'
$CLICKHOUSE_CLIENT --max_parser_depth 100 --param_e="$deep" -q 'SELECT {e:Expression}' 2>&1 | grep -o -m1 TOO_DEEP_RECURSION

bt=$(printf '(%.0s' {1..100})1$(printf ')%.0s' {1..100})
$CLICKHOUSE_CLIENT --param_e="$bt" -q 'SELECT {e:Expression}'
$CLICKHOUSE_CLIENT --max_parser_backtracks 20 --param_e="$bt" -q 'SELECT {e:Expression}' 2>&1 | grep -o -m1 TOO_SLOW_PARSING

long=$(printf '1 + %.0s' {1..50})1
$CLICKHOUSE_CLIENT --param_e="$long" -q 'SELECT {e:Expression}'
$CLICKHOUSE_CLIENT --max_query_size 100 --param_e="$long" -q 'SELECT {e:Expression}' 2>&1 | grep -o -m1 'Max query size exceeded'

$CLICKHOUSE_FORMAT --oneline --query 'SELECT {e:Expression} AS z FROM t WHERE {c:Expression}'
