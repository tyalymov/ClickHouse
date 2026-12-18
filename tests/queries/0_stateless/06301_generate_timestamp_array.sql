-- Each unit
SELECT generate_timestamp_array(toDateTime64('2024-03-07 10:00:00.000000000', 9, 'UTC'), toDateTime64('2024-03-07 10:00:00.000000002', 9, 'UTC'), INTERVAL 1 NANOSECOND);
SELECT generate_timestamp_array(toDateTime64('2024-03-07 10:00:00', 6, 'UTC'), toDateTime64('2024-03-07 10:00:00.000002', 6, 'UTC'), INTERVAL 1 MICROSECOND);
SELECT generate_timestamp_array(toDateTime64('2024-03-07 10:00:00', 3, 'UTC'), toDateTime64('2024-03-07 10:00:00.750', 3, 'UTC'), INTERVAL 250 MILLISECOND);
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 10:00:02', 'UTC'), INTERVAL 1 SECOND);
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 10:30:00', 'UTC'), INTERVAL 15 MINUTE);
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), INTERVAL 1 HOUR);
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-09 10:00:00', 'UTC'), INTERVAL 1 DAY);

-- Negative step, one element, empty arrays
SELECT generate_timestamp_array(toDateTime('2024-03-07 12:00:00', 'UTC'), toDateTime('2024-03-07 10:00:00', 'UTC'), INTERVAL -1 HOUR);
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 10:00:00', 'UTC'), INTERVAL 1 HOUR);
SELECT generate_timestamp_array(toDateTime('2024-03-07 12:00:00', 'UTC'), toDateTime('2024-03-07 10:00:00', 'UTC'), INTERVAL 1 HOUR);

-- Result types: the precision follows the step when it is finer
SELECT toTypeName(generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), INTERVAL 1 HOUR));
SELECT toTypeName(generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 10:00:01', 'UTC'), INTERVAL 500 MILLISECOND));
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 10:00:01', 'UTC'), INTERVAL 500 MILLISECOND);
SELECT toTypeName(generate_timestamp_array(toDateTime64('2024-03-07 10:00:00', 6, 'UTC'), toDateTime64('2024-03-07 10:00:01', 6, 'UTC'), INTERVAL 1 MILLISECOND));
SELECT toTypeName(generate_timestamp_array(toDateTime64('2024-03-07 10:00:00', 3, 'UTC'), toDateTime64('2024-03-07 10:00:01', 6, 'UTC'), INTERVAL 1 SECOND));
SELECT toTypeName(generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime64('2024-03-07 10:00:01', 3, 'UTC'), INTERVAL 1 SECOND));
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime64('2024-03-07 10:00:01.5', 3, 'UTC'), INTERVAL 1 SECOND);
SELECT generate_timestamp_array(toDateTime64('2024-03-07 10:00:01.5', 1, 'UTC'), toDateTime('2024-03-07 10:00:00', 'UTC'), INTERVAL -1 SECOND);

-- A day is 86400 seconds, also on a daylight saving day
SELECT generate_timestamp_array(toDateTime('2024-03-30 12:00:00', 'Europe/Amsterdam'), toDateTime('2024-04-01 12:00:00', 'Europe/Amsterdam'), INTERVAL 1 DAY);

-- Case-insensitive name and the BigQuery literal syntax: only the type, because the literal is parsed in the session time zone
SELECT toTypeName(GENERATE_TIMESTAMP_ARRAY(TIMESTAMP '2016-10-05 00:00:00', TIMESTAMP '2016-10-07 00:00:00', INTERVAL 1 DAY)) LIKE 'Array(DateTime%';

-- Non-constant start and end
SELECT number, generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 10:00:00', 'UTC') + number, INTERVAL 1 SECOND) FROM numbers(3);

-- Overflow at the end of the range
SELECT generate_timestamp_array(toDateTime64('2262-04-11 23:47:15', 9, 'UTC'), toDateTime64('2262-04-11 23:47:16', 9, 'UTC'), INTERVAL 1 DAY);
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), INTERVAL 9223372036854775807 DAY);
SELECT generate_timestamp_array(toDateTime('2106-02-07 06:28:13', 'UTC'), toDateTime('2106-02-07 06:28:15', 'UTC'), INTERVAL 1 SECOND);

-- A step longer than `Int64` nanoseconds from the other side of 1970
SELECT generate_timestamp_array(toDateTime64('1960-01-01 00:00:00', 9, 'UTC'), toDateTime64('2262-04-11 23:47:16', 9, 'UTC'), INTERVAL 2562048 HOUR);
SELECT generate_timestamp_array(toDateTime64('2262-04-11 23:47:16', 9, 'UTC'), toDateTime64('1960-01-01 00:00:00', 9, 'UTC'), INTERVAL -2562048 HOUR);

-- An argument that does not fit the scale of the result
SELECT generate_timestamp_array(toDateTime64('3000-01-01 00:00:00', 3, 'UTC'), toDateTime64('3000-01-01 00:00:01', 3, 'UTC'), INTERVAL 1 NANOSECOND); -- { serverError DECIMAL_OVERFLOW }
SELECT generate_timestamp_array(toDateTime64('1500-01-01 00:00:00', 3, 'UTC'), toDateTime64('1500-01-01 00:00:01', 3, 'UTC'), INTERVAL 500000000 NANOSECOND); -- { serverError DECIMAL_OVERFLOW }
SELECT generate_timestamp_array(toDateTime64('2020-01-01 00:00:00', 9, 'UTC'), toDateTime64('3000-01-01 00:00:00', 3, 'UTC'), INTERVAL 1 DAY); -- { serverError DECIMAL_OVERFLOW }

-- Nullable arguments
SELECT generate_timestamp_array(NULL, toDateTime('2024-03-07 10:00:00', 'UTC'), INTERVAL 1 HOUR);

-- The size limit is 1000000 elements per array
SELECT length(generate_timestamp_array(toDateTime('2024-03-07 00:00:00', 'UTC'), toDateTime('2024-03-07 00:00:00', 'UTC') + 999999, INTERVAL 1 SECOND));
SELECT length(generate_timestamp_array(toDateTime('2024-03-07 00:00:00', 'UTC'), toDateTime('2024-03-07 00:00:00', 'UTC') + 1000000, INTERVAL 1 SECOND)); -- { serverError ARGUMENT_OUT_OF_BOUND }

-- Errors
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), INTERVAL 0 HOUR); -- { serverError BAD_ARGUMENTS }
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), toIntervalHour(number + 1)) FROM numbers(1); -- { serverError ILLEGAL_COLUMN }
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), INTERVAL 1 WEEK); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), INTERVAL 1 MONTH); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_timestamp_array(toDate('2024-03-07'), toDate('2024-03-08'), INTERVAL 1 HOUR); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC'), 1); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_timestamp_array(toDateTime('2024-03-07 10:00:00', 'UTC'), toDateTime('2024-03-07 12:00:00', 'UTC')); -- { serverError NUMBER_OF_ARGUMENTS_DOESNT_MATCH }
