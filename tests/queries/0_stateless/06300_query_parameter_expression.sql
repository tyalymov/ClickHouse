SET param_e = 'number * 2';
SELECT {e:Expression} FROM numbers(3);
SELECT {e:Expression } FROM numbers(1);

SET param_c = '1 OR 1';
SELECT 0 AND {c:Expression};
EXPLAIN AST SELECT 0 AND {c:Expression};

SET param_w = 'number % 2 = 0';
SELECT number FROM numbers(5) WHERE {w:Expression};

SET param_f = 'x -> x * 10';
SELECT arrayMap({f:Expression}, [1, 2]);

SET param_s = '(SELECT 42)';
SELECT {s:Expression};

SELECT {q:Expression} SETTINGS param_q = '2 + 2';

SET param_a = 'number + 1 AS b';
SELECT {a:Expression}, b * 10 FROM numbers(2);
SELECT {a:Expression} AS z FROM numbers(1) FORMAT TSVWithNames;
SELECT {a:Expression} AS z, b FROM numbers(1); -- { serverError UNKNOWN_IDENTIFIER }

-- An alias inside the value is allowed only in the select list and `WITH`; an alias of the parameter is allowed where the grammar has one.
SET param_k = 'number = 1 AS k';
SELECT number FROM numbers(3) WHERE {k:Expression}; -- { serverError BAD_QUERY_PARAMETER }
SELECT number FROM numbers(3) WHERE {k:Expression} AS z;
WITH {k:Expression} SELECT k FROM numbers(2);
SET param_ok = 'number AS k, 1';
SELECT number FROM numbers(3) ORDER BY {ok:ExpressionList}; -- { serverError BAD_QUERY_PARAMETER }

-- `error`: the client substitutes parameters itself when it adds random `MergeTree` settings.
SET param_p = 'a + 1 AS k';
CREATE TABLE t_query_parameter_expression_projection (a UInt8, PROJECTION p (SELECT a ORDER BY {p:Expression})) ENGINE = MergeTree ORDER BY a; -- { error BAD_QUERY_PARAMETER }
SET param_p = 'a + 1';
CREATE TABLE t_query_parameter_expression_projection (a UInt8, PROJECTION p (SELECT a ORDER BY {p:Expression})) ENGINE = MergeTree ORDER BY a;
DROP TABLE t_query_parameter_expression_projection;

SET param_star = '*';
SELECT {star:Expression} AS z; -- { serverError BAD_QUERY_PARAMETER }

-- A column matcher as the value is allowed only in the select list and `WITH`, as an alias inside the value.
SELECT {star:Expression} FROM (SELECT 1 AS a, 2 AS b);
SELECT {star:Expression} LIKE 'a' FROM (SELECT 'a' AS a, 'b' AS b); -- { serverError BAD_QUERY_PARAMETER }
CREATE TABLE t_query_parameter_expression_matcher (a UInt8) ENGINE = Memory;
-- `error`: with some settings the client parses the inline data of `INSERT` itself.
INSERT INTO t_query_parameter_expression_matcher VALUES ({star:Expression}); -- { error BAD_QUERY_PARAMETER }
DROP TABLE t_query_parameter_expression_matcher;
CREATE TABLE t_query_parameter_expression_default (a UInt8, c UInt8 DEFAULT {star:Expression}) ENGINE = MergeTree ORDER BY a; -- { error BAD_QUERY_PARAMETER }
SET param_ls = 'a + 1, *';
SELECT {ls:ExpressionList} FROM (SELECT 1 AS a);
SELECT count() FROM (SELECT 1 AS a) GROUP BY {ls:ExpressionList}; -- { serverError BAD_QUERY_PARAMETER }

SELECT {missing:Expression}; -- { serverError UNKNOWN_QUERY_PARAMETER }
SELECT {e:expression} FROM numbers(1); -- { serverError UNKNOWN_TYPE }

CREATE TABLE t_query_parameter_expression (x UInt64) ENGINE = Memory;

SET param_bad = '1; DROP TABLE t_query_parameter_expression';
SELECT {bad:Expression}; -- { serverError SYNTAX_ERROR }
EXISTS TABLE t_query_parameter_expression;

SET param_bad = '1) UNION ALL SELECT (2';
SELECT ({bad:Expression}); -- { serverError SYNTAX_ERROR }
SET param_bad = '1, 2';
SELECT {bad:Expression}; -- { serverError SYNTAX_ERROR }
SET param_bad = '1 +';
SELECT {bad:Expression}; -- { serverError SYNTAX_ERROR }
SET param_bad = 'SELECT 1';
SELECT {bad:Expression}; -- { serverError SYNTAX_ERROR }
SET param_bad = '';
SELECT {bad:Expression}; -- { serverError SYNTAX_ERROR }

SET param_x = 1;
SET param_n = '{x:UInt8} + 1';
SELECT {n:Expression}; -- { serverError BAD_QUERY_PARAMETER }
SET param_n = '{x:Identifier}';
SELECT {n:Expression}; -- { serverError BAD_QUERY_PARAMETER }
SET param_n = '1 AS {x:Identifier}';
SELECT {n:Expression}; -- { serverError BAD_QUERY_PARAMETER }
SET param_n = '(SELECT {x:UInt8})';
SELECT {n:Expression}; -- { serverError BAD_QUERY_PARAMETER }
SET param_n = '{n:Expression}';
SELECT {n:Expression}; -- { serverError BAD_QUERY_PARAMETER }

SET param_t = '1';
SELECT 1 SETTINGS max_threads = {t:Expression}; -- { clientError BAD_QUERY_PARAMETER }

SET param_v = '1 + 2';
INSERT INTO t_query_parameter_expression VALUES ({v:Expression});
INSERT INTO t_query_parameter_expression VALUES ({v:Expression} + 1), (5), ({v:Expression} + 2);
INSERT INTO t_query_parameter_expression VALUES ({v:Expression} * 3), ({v:Expression} * 2);
SELECT * FROM t_query_parameter_expression ORDER BY x;

CREATE VIEW v_query_parameter_expression AS SELECT number FROM numbers(5) WHERE {e:Expression};
SELECT * FROM v_query_parameter_expression(e = 'number = 1'); -- { serverError BAD_QUERY_PARAMETER }

DROP VIEW v_query_parameter_expression;
DROP TABLE t_query_parameter_expression;

-- The whole `EXPRESSION` of a dictionary attribute: the value is the expression, also when it is a literal.
SET param_attr_literal = '5';
SET param_attr_column = 'k + 1';
CREATE TABLE t_query_parameter_expression_source (k UInt64) ENGINE = Memory;
INSERT INTO t_query_parameter_expression_source VALUES (1);
CREATE DICTIONARY d_query_parameter_expression
(
    k UInt64,
    a UInt64 EXPRESSION {attr_literal:Expression},
    b UInt64 EXPRESSION {attr_column:Expression}
)
PRIMARY KEY k SOURCE(CLICKHOUSE(TABLE 't_query_parameter_expression_source')) LAYOUT(FLAT()) LIFETIME(0);
SELECT dictGet('d_query_parameter_expression', ('a', 'b'), 1::UInt64);
DROP DICTIONARY d_query_parameter_expression;
DROP TABLE t_query_parameter_expression_source;

SELECT formatQuery('SELECT {e:Expression} AS z FROM t WHERE {c:Expression}');
