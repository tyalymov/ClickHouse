-- Random settings limits: use_query_condition_cache=(0, 0); force_primary_key_reverse_order=(0, 0); use_skip_indexes_on_data_read=(0, 0)
-- `NOT (str = '1')` and `str != '1'` reach `KeyCondition` as `notEquals(str, '1')`, which is `key = 0` for `ORDER BY str = '1'`.
-- https://github.com/ClickHouse/ClickHouse/issues/22940

DROP TABLE IF EXISTS t_eq;
DROP TABLE IF EXISTS t_str;
DROP TABLE IF EXISTS t_eq_mm;
DROP TABLE IF EXISTS t_eq_null;
DROP TABLE IF EXISTS t_float;
DROP TABLE IF EXISTS t_is_null;
DROP TABLE IF EXISTS t_two;
DROP TABLE IF EXISTS t_raw;
DROP TABLE IF EXISTS t_raw_arg;

-- 16 rows, 2 of them with `str = '1'`, 8 granules of 2 rows. The key is 0 in the first 7 granules and 1 in the
-- last one. The primary index stores only the first key of a granule, so granule 6 reads as [0, 1].
CREATE TABLE t_eq (n UInt64, str String) ENGINE = MergeTree ORDER BY str = '1'
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760;
INSERT INTO t_eq SELECT number, toString(number % 8) FROM numbers(16);

-- Plan-based parallel replicas prefix these EXPLAIN lines with `│`.
SELECT 'eq', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE str = '1') WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'eq = 1', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE (str = '1') = 1) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'eq = true', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE (str = '1') = true) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT '1 = eq', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE 1 = (str = '1')) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'NOT eq', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE NOT (str = '1')) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'eq = 0', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE (str = '1') = 0) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'eq = false', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE (str = '1') = false) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'eq != 1', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE (str = '1') != 1) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT '0 = eq', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE 0 = (str = '1')) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'ne', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE str != '1') WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'NOT eq AND n', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE NOT (str = '1') AND n < 100) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'NOT eq, one atom per leaf', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE NOT (str = '1') SETTINGS analyze_index_with_multiple_key_columns_per_condition = 0) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'eq, one atom per leaf', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq WHERE str = '1' SETTINGS analyze_index_with_multiple_key_columns_per_condition = 0) WHERE explain LIKE '%Parts: % | Granules: %';

-- Counts through the exact-range path (implicit projections) and through a full scan must agree.
SELECT 'eq values',
    (SELECT count() FROM t_eq WHERE str = '1'),
    (SELECT count() FROM t_eq WHERE NOT (str = '1') SETTINGS optimize_use_projections = 1, optimize_use_implicit_projections = 1),
    (SELECT count() FROM t_eq WHERE NOT (str = '1') SETTINGS optimize_use_projections = 1, optimize_use_implicit_projections = 1, analyze_index_with_multiple_key_columns_per_condition = 0),
    (SELECT count() FROM t_eq WHERE str != '1' SETTINGS optimize_use_projections = 1, optimize_use_implicit_projections = 1, analyze_index_with_multiple_key_columns_per_condition = 0),
    (SELECT count() FROM t_eq WHERE (str = '1') = 0),
    (SELECT count() FROM t_eq WHERE NOT (str = '1') SETTINGS use_primary_key = 0),
    (SELECT sum(n) FROM t_eq WHERE NOT (str = '1'));

-- A key on `str` itself: `str != '1'` keeps its exact atom on `str`. 4 rows of '1', then 12 rows of '2'.
CREATE TABLE t_str (n UInt64, str String) ENGINE = MergeTree ORDER BY str
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760;
INSERT INTO t_str SELECT number, if(number < 4, '1', '2') FROM numbers(16);
SELECT 'str key ne', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_str WHERE str != '1') WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'str key NOT eq', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_str WHERE NOT (str = '1')) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'str key values', (SELECT count() FROM t_str WHERE str != '1'), (SELECT count() FROM t_str WHERE NOT (str = '1') SETTINGS optimize_use_projections = 1, optimize_use_implicit_projections = 1);

-- A `minmax` skip index over the expression goes through `KeyCondition` too. Only granule 0 has `str = '1'`.
CREATE TABLE t_eq_mm (n UInt64, str String, INDEX i_mm str = '1' TYPE minmax GRANULARITY 1) ENGINE = MergeTree ORDER BY n
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760;
INSERT INTO t_eq_mm SELECT number, if(number < 2, '1', '2') FROM numbers(16);
SELECT 'minmax eq', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq_mm WHERE str = '1') WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'minmax NOT eq', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq_mm WHERE NOT (str = '1')) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'minmax values', (SELECT count() FROM t_eq_mm WHERE NOT (str = '1')), (SELECT count() FROM t_eq_mm WHERE NOT (str = '1') SETTINGS use_skip_indexes = 0);

-- `Nullable`: the negation is not read as `key = 0`, the same as for a bare `Nullable` key column.
CREATE TABLE t_eq_null (n UInt64, s Nullable(String)) ENGINE = MergeTree ORDER BY s = '1'
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760, allow_nullable_key = 1;
INSERT INTO t_eq_null SELECT number, if(number % 8 = 0, NULL, toString(number % 4)) FROM numbers(16);
SELECT 'nullable NOT eq', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_eq_null WHERE NOT (s = '1')) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'nullable values',
    (SELECT count() FROM t_eq_null WHERE NOT (s = '1')),
    (SELECT count() FROM t_eq_null WHERE s != '1' SETTINGS optimize_use_projections = 1, optimize_use_implicit_projections = 1),
    (SELECT count() FROM t_eq_null WHERE s != '1' SETTINGS use_primary_key = 0);

-- Float: `x >= 0.5` is not the complement of `x < 0.5` (both are false for NaN), so it must not be read as `key = 0`.
-- `NOT (x < 0.5)` keeps its `not` (the fold is blocked for floats) and already uses the key.
CREATE TABLE t_float (x Float64) ENGINE = MergeTree ORDER BY x < 0.5
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760;
INSERT INTO t_float SELECT if(number % 4 = 0, nan, number / 16) FROM numbers(16);
SELECT 'float NOT less', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT x FROM t_float WHERE NOT (x < 0.5)) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'float ge', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT x FROM t_float WHERE x >= 0.5) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'float values',
    (SELECT count() FROM t_float WHERE NOT (x < 0.5)),
    (SELECT count() FROM t_float WHERE x >= 0.5 SETTINGS optimize_use_projections = 1, optimize_use_implicit_projections = 1),
    (SELECT count() FROM t_float WHERE x >= 0.5 SETTINGS use_primary_key = 0);

-- Another pair of complements: `isNotNull(s)` with `ORDER BY isNull(s)`. The 2 NULL rows sort last.
CREATE TABLE t_is_null (n UInt64, s Nullable(String)) ENGINE = MergeTree ORDER BY isNull(s)
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760;
INSERT INTO t_is_null SELECT number, if(number < 2, NULL, 'a') FROM numbers(16);
SELECT 'isNotNull', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_is_null WHERE isNotNull(s)) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'NOT isNull', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_is_null WHERE NOT isNull(s)) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'isNull values',
    (SELECT count() FROM t_is_null WHERE isNotNull(s) SETTINGS optimize_use_projections = 1, optimize_use_implicit_projections = 1),
    (SELECT count() FROM t_is_null WHERE isNotNull(s) SETTINGS use_primary_key = 0);

-- With one atom per leaf, an exact atom on an earlier key column is kept. 3 granules have `x >= 12`.
CREATE TABLE t_two (x UInt64) ENGINE = MergeTree ORDER BY (x, x < 12)
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760;
INSERT INTO t_two SELECT number FROM numbers(16);
SELECT 'two columns, one atom per leaf', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT x FROM t_two WHERE x >= 12 SETTINGS analyze_index_with_multiple_key_columns_per_condition = 0) WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'two columns values', (SELECT count() FROM t_two WHERE x >= 12 SETTINGS analyze_index_with_multiple_key_columns_per_condition = 0), (SELECT count() FROM t_two WHERE x >= 12 SETTINGS use_primary_key = 0);

-- A table column that is only named like the expression holds any value, so it is not read as `key = 0`.
CREATE TABLE t_raw (n UInt64, str String, `equals(str, '1')` UInt8) ENGINE = MergeTree ORDER BY `equals(str, '1')`
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760;
INSERT INTO t_raw SELECT number, toString(number % 8), number < 4 FROM numbers(16);
SELECT 'raw column ne', trimBoth(replaceAll(explain, '│', '')) FROM (EXPLAIN indexes = 1 SELECT n FROM t_raw WHERE str != '1') WHERE explain LIKE '%Parts: % | Granules: %';
SELECT 'raw column values', (SELECT count() FROM t_raw WHERE str != '1' SETTINGS optimize_use_projections = 1, optimize_use_implicit_projections = 1), (SELECT count() FROM t_raw WHERE str != '1' SETTINGS use_primary_key = 0);

-- The same for an argument: the key reads a column named `lower(s)`, the filter computes `lower(s)`.
CREATE TABLE t_raw_arg (n UInt64, s String, `lower(s)` String) ENGINE = MergeTree ORDER BY `lower(s)` = 'a'
SETTINGS index_granularity = 2, index_granularity_bytes = 10485760;
INSERT INTO t_raw_arg SELECT number, if(number % 8 = 0, 'A', 'b'), if(number % 3 = 0, 'a', 'c') FROM numbers(32);
SELECT 'raw argument values', (SELECT count() FROM t_raw_arg WHERE lower(s) != 'a'), (SELECT count() FROM t_raw_arg WHERE lower(s) != 'a' SETTINGS use_primary_key = 0);

DROP TABLE t_eq;
DROP TABLE t_str;
DROP TABLE t_eq_mm;
DROP TABLE t_eq_null;
DROP TABLE t_float;
DROP TABLE t_is_null;
DROP TABLE t_two;
DROP TABLE t_raw;
DROP TABLE t_raw_arg;
