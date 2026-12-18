SET param_l = 'number, number * 10 AS t';
SELECT 'x', {l:ExpressionList} FROM numbers(2) FORMAT TSVWithNames;
SELECT {l:ExpressionList}, t + 1 FROM numbers(1);

SET param_args = '\'b\', \'c\'';
SELECT concat('a', {args:ExpressionList}, 'd');
EXPLAIN AST SELECT concat('a', {args:ExpressionList});
SELECT count() FROM numbers({args2:ExpressionList}) SETTINGS param_args2 = '5, 10';

SET param_n = '1, 2';
SELECT (0, {n:ExpressionList}), [0, {n:ExpressionList}];
SELECT ({n:ExpressionList});

SET param_in = '1, 3';
SELECT number FROM numbers(5) WHERE number IN ({in:ExpressionList});

SET param_g = 'number % 2, number % 3';
SELECT number % 2 AS a, number % 3 AS b, count() FROM numbers(12) GROUP BY {g:ExpressionList} ORDER BY a, b;

SET param_o = 'number % 2, number';
SELECT number FROM numbers(4) ORDER BY {o:ExpressionList};
SELECT number FROM numbers(4) ORDER BY {o:ExpressionList} DESC;
SELECT number, row_number() OVER (PARTITION BY {g:ExpressionList} ORDER BY number) FROM numbers(7) ORDER BY number;

SET param_one = 'number = 2';
SELECT number FROM numbers(4) WHERE {one:ExpressionList};
SET param_five = '5';
SELECT 1 + {five:ExpressionList}, {five:ExpressionList} AS z FORMAT TSVWithNames;

SELECT number FROM numbers(4) WHERE {n:ExpressionList}; -- { serverError BAD_QUERY_PARAMETER }
SELECT 1 + {n:ExpressionList}; -- { serverError BAD_QUERY_PARAMETER }
SELECT 1 IN {n:ExpressionList}; -- { serverError BAD_QUERY_PARAMETER }
SELECT {n:ExpressionList} AS z; -- { serverError BAD_QUERY_PARAMETER }
SELECT {n:Expression}; -- { serverError SYNTAX_ERROR }

SET param_bad = '1,';
SELECT {bad:ExpressionList}; -- { serverError SYNTAX_ERROR }
SET param_bad = '1; SELECT 2';
SELECT {bad:ExpressionList}; -- { serverError SYNTAX_ERROR }
SET param_bad = '1, {x:UInt8}';
SET param_x = 1;
SELECT {bad:ExpressionList}; -- { serverError BAD_QUERY_PARAMETER }
SET param_bad = '1';
SELECT 1 SETTINGS max_threads = {bad:ExpressionList}; -- { clientError BAD_QUERY_PARAMETER }

SELECT formatQuery('SELECT a, {l:ExpressionList}, f({l:ExpressionList}), [{l:ExpressionList}] FROM t WHERE x IN ({l:ExpressionList}) GROUP BY {l:ExpressionList} ORDER BY {l:ExpressionList} DESC');

-- The logged query is formatted from the substituted tree and must parse back to the same text.
SET param_in = '1, 3';
SET param_o = 'number % 2, number';
SELECT number FROM numbers(5) WHERE number IN ({in:ExpressionList}) ORDER BY {o:ExpressionList} DESC SETTINGS log_comment = '06302_logged_query' FORMAT Null;
SYSTEM FLUSH LOGS query_log;
SELECT formatQuerySingleLine(query) = query, query
FROM system.query_log
WHERE current_database = currentDatabase() AND log_comment = '06302_logged_query' AND type = 'QueryFinish';
