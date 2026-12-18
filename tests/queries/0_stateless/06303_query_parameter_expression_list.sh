#!/usr/bin/env bash

CUR_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=../shell_config.sh
. "$CUR_DIR"/../shell_config.sh

$CLICKHOUSE_CLIENT --param_l='number, number * 10' -q 'SELECT {l:ExpressionList} FROM numbers(2)'
${CLICKHOUSE_CURL} -sS "${CLICKHOUSE_URL}&param_l=1,2" -d 'SELECT [0, {l:ExpressionList}]'
${CLICKHOUSE_CURL} -sS -o /dev/null -w '%{http_code}\n' "${CLICKHOUSE_URL}&param_l=1%3B%20SELECT%202" -d 'SELECT {l:ExpressionList}'

$CLICKHOUSE_CLIENT --param_l='1,' -q 'SELECT {l:ExpressionList}' 2>&1 | grep -o -m1 SYNTAX_ERROR
$CLICKHOUSE_CLIENT --param_l='1, {x:UInt8}' --param_x=1 -q 'SELECT {l:ExpressionList}' 2>&1 | grep -o -m1 BAD_QUERY_PARAMETER

deep=$(printf '(%.0s' {1..40})1$(printf ')%.0s' {1..40})
$CLICKHOUSE_CLIENT --param_l="1, $deep" -q 'SELECT {l:ExpressionList}'
$CLICKHOUSE_CLIENT --max_parser_depth 100 --param_l="1, $deep" -q 'SELECT {l:ExpressionList}' 2>&1 | grep -o -m1 TOO_DEEP_RECURSION

$CLICKHOUSE_FORMAT --oneline --query 'SELECT a, {l:ExpressionList} FROM t WHERE x IN ({l:ExpressionList}) ORDER BY {o:ExpressionList} DESC'
