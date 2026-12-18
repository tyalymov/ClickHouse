SET param_l = 'number, number * 10 AS t';
SELECT 'x', {l:ExpressionList} FROM numbers(2) FORMAT TSVWithNames;
SELECT {l:ExpressionList}, t + 1 FROM numbers(1);

SET param_args = '\'b\', \'c\'';
EXPLAIN AST SELECT ('a', {args:ExpressionList});

-- In function arguments other than `(...)` and `[...]` a list parameter is one argument.
SELECT concat('a', {args:ExpressionList}, 'd'); -- { serverError BAD_QUERY_PARAMETER }
SELECT concat('a', {arg:ExpressionList}, 'd') SETTINGS param_arg = '\'b\'';
SELECT count() FROM numbers({args2:ExpressionList}) SETTINGS param_args2 = '5, 10'; -- { serverError BAD_QUERY_PARAMETER }
SELECT count() FROM numbers({args2:ExpressionList}) SETTINGS param_args2 = '5';
SET param_case = '0, \'injected\', 1';
SELECT CASE WHEN {case:ExpressionList} THEN 'yes' ELSE 'no' END; -- { serverError BAD_QUERY_PARAMETER }
SET param_cast = '1, \'String\'';
SELECT CAST({cast:ExpressionList} AS Int8); -- { serverError BAD_QUERY_PARAMETER }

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
SELECT number FROM numbers(12) ORDER BY number LIMIT 1 BY {g:ExpressionList};

SET param_w = '1 AS x, 2 AS y';
WITH {w:ExpressionList} SELECT x + y;
SET param_aj = 'arr, brr';
SELECT arr, brr FROM (SELECT [1, 2] AS arr, [3, 4] AS brr) ARRAY JOIN {aj:ExpressionList};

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

SET param_m = 'number % 2';
SET param_s = 1;
SELECT number FROM numbers(3) WHERE number > 0 ORDER BY {m:ExpressionList} WITH FILL FROM 0 TO {s:UInt8} * 3 STEP {s:UInt8};

CREATE TABLE t_query_parameter_expression_list (a Array(UInt64)) ENGINE = Memory;
SET param_l = '1, 2';
INSERT INTO t_query_parameter_expression_list VALUES ([{l:ExpressionList}, 9]), ([0]);
SELECT * FROM t_query_parameter_expression_list ORDER BY a;
DROP TABLE t_query_parameter_expression_list;

-- The number of fields of a partition tuple is counted after the splice.
CREATE TABLE t_query_parameter_expression_list_partition (a UInt8, b UInt8, c UInt8) ENGINE = MergeTree PARTITION BY (a, b, c) ORDER BY a;
INSERT INTO t_query_parameter_expression_list_partition VALUES (1, 2, 3), (1, 2, 4);
SET param_l = '2, 3';
ALTER TABLE t_query_parameter_expression_list_partition DROP PARTITION (1, {l:ExpressionList});
SELECT * FROM t_query_parameter_expression_list_partition;
DROP TABLE t_query_parameter_expression_list_partition;
CREATE TABLE t_query_parameter_expression_list_partition (a UInt8, b UInt8, c UInt8) ENGINE = MergeTree PARTITION BY (a, b) ORDER BY a;
ALTER TABLE t_query_parameter_expression_list_partition DROP PARTITION (1, {l:ExpressionList}); -- { serverError INVALID_PARTITION_VALUE }
DROP TABLE t_query_parameter_expression_list_partition;

SELECT formatQuery('SELECT a, {l:ExpressionList}, f({l:ExpressionList}), [{l:ExpressionList}] FROM t WHERE x IN ({l:ExpressionList}) GROUP BY {l:ExpressionList} ORDER BY {l:ExpressionList} DESC');

-- The logged query is formatted from the substituted tree and must parse back to the same text.
SELECT number FROM numbers(5) WHERE number IN ({in:ExpressionList}) ORDER BY {o:ExpressionList} DESC SETTINGS log_comment = '06302_logged_query' FORMAT Null;
SYSTEM FLUSH LOGS query_log;
SELECT formatQuerySingleLine(query) = query, query
FROM system.query_log
WHERE current_database = currentDatabase() AND log_comment = '06302_logged_query' AND type = 'QueryFinish';
