-- Tags: no-fasttest
-- Tag no-fasttest: RapidJSON (allow_simdjson = 0) is not built in fasttest

-- A key with a zero byte matches only the same key, in both parsers.
SET allow_simdjson = 1;
SELECT JSONExtractInt('{"a\\u0000b":1,"a":2}', 'a\0b'), JSONHas('{"a":2}', 'a\0b'), JSONExtractInt(materialize('{"a\\u0000b":1,"a":2}'), materialize('a\0b'));

SET allow_simdjson = 0;
SELECT JSONExtractInt('{"a\\u0000b":1,"a":2}', 'a\0b'), JSONHas('{"a":2}', 'a\0b'), JSONExtractInt(materialize('{"a\\u0000b":1,"a":2}'), materialize('a\0b'));
