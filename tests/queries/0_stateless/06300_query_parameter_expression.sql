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

SET param_star = '*';
SELECT {star:Expression} AS z; -- { serverError BAD_QUERY_PARAMETER }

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
SELECT * FROM t_query_parameter_expression;

CREATE VIEW v_query_parameter_expression AS SELECT number FROM numbers(5) WHERE {e:Expression};
SELECT * FROM v_query_parameter_expression(e = 'number = 1'); -- { serverError BAD_QUERY_PARAMETER }

DROP VIEW v_query_parameter_expression;
DROP TABLE t_query_parameter_expression;

SELECT formatQuery('SELECT {e:Expression} AS z FROM t WHERE {c:Expression}');
