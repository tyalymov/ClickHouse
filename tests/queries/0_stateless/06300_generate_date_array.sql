-- Default step
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'));

-- Each unit
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL 2 DAY);
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-04-01'), INTERVAL 1 WEEK);
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-08-07'), INTERVAL 1 MONTH);
SELECT generate_date_array(toDate('2024-03-07'), toDate('2025-03-07'), INTERVAL 1 QUARTER);
SELECT generate_date_array(toDate('2024-02-29'), toDate('2027-03-01'), INTERVAL 1 YEAR);

-- End of month: each date is the previous one plus the step
SELECT generate_date_array(toDate('2024-01-31'), toDate('2024-05-31'), INTERVAL 1 MONTH);

-- Negative step, crossing a month boundary and a leap day
SELECT generate_date_array(toDate('2024-03-02'), toDate('2024-02-27'), INTERVAL -1 DAY);
SELECT generate_date_array(toDate('2024-05-31'), toDate('2024-01-31'), INTERVAL -1 MONTH);

-- One element, empty arrays
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-07'), INTERVAL -1 DAY);
SELECT generate_date_array(toDate('2024-03-11'), toDate('2024-03-07'));
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL -1 DAY);

-- A step longer than the whole range
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL 9223372036854775807 DAY);
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL 9223372036854775807 WEEK);
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL 9223372036854775807 QUARTER);
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL 9223372036854775807 YEAR);
SELECT generate_date_array(toDate32('2024-03-07'), toDate32('9999-12-31'), INTERVAL 9223372036854775807 MONTH);

-- Ends of the ranges of Date and Date32: no wrap, no saturated extra element
SELECT generate_date_array(toDate('2149-06-04'), toDate('2149-06-06'));
SELECT generate_date_array(toDate32('9999-10-31'), toDate32('9999-12-31'), INTERVAL 1 MONTH);
SELECT generate_date_array(toDate32('9998-03-01'), toDate32('9999-12-31'), INTERVAL 5 YEAR);
SELECT generate_date_array(toDate32('0000-02-15'), toDate32('0000-01-01'), INTERVAL -1 MONTH);

-- Date32 before 1970 and across 1900 (the edge of the lookup table)
SELECT generate_date_array(toDate32('1899-11-30'), toDate32('1900-02-28'), INTERVAL 1 MONTH);

-- Result types
SELECT toTypeName(generate_date_array(toDate('2024-03-07'), toDate('2024-03-08')));
SELECT toTypeName(generate_date_array(toDate32('2024-03-07'), toDate32('2024-03-08')));
SELECT toTypeName(generate_date_array(toDate('2024-03-07'), toDate32('2024-03-08')));
SELECT generate_date_array(toDate('2024-03-07'), toDate32('2024-03-08'));

-- Case-insensitive name and the BigQuery literal syntax
SELECT GENERATE_DATE_ARRAY(DATE '2016-10-05', DATE '2016-10-08');

-- Non-constant start and end
SELECT number, generate_date_array(toDate('2024-03-07') + number, toDate('2024-03-07') + 2 * number) FROM numbers(4);

-- Nullable arguments
SELECT generate_date_array(NULL, toDate('2024-03-07'));
SELECT toTypeName(generate_date_array(toNullable(toDate('2024-03-07')), toDate('2024-03-08')));
SELECT generate_date_array(toNullable(toDate('2024-03-07')), toDate('2024-03-08'));

-- The size limit is 1000000 elements per array
SELECT length(generate_date_array(toDate32('1000-01-01'), toDate32('1000-01-01') + 999999));
SELECT length(generate_date_array(toDate32('1000-01-01'), toDate32('1000-01-01') + 1000000)); -- { serverError ARGUMENT_OUT_OF_BOUND }
SELECT generate_date_array(toDate32('0000-01-01'), toDate32('9999-12-31')); -- { serverError ARGUMENT_OUT_OF_BOUND }

-- Errors
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL 0 DAY); -- { serverError BAD_ARGUMENTS }
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-09'), toIntervalDay(number + 1)) FROM numbers(1); -- { serverError ILLEGAL_COLUMN }
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL 1 HOUR); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), 1); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_date_array(toDateTime('2024-03-07 00:00:00'), toDateTime('2024-03-11 00:00:00')); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_date_array('2024-03-07', '2024-03-11'); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_date_array(1, 5); -- { serverError ILLEGAL_TYPE_OF_ARGUMENT }
SELECT generate_date_array(toDate('2024-03-07')); -- { serverError NUMBER_OF_ARGUMENTS_DOESNT_MATCH }
SELECT generate_date_array(toDate('2024-03-07'), toDate('2024-03-11'), INTERVAL 1 DAY, 1); -- { serverError NUMBER_OF_ARGUMENTS_DOESNT_MATCH }
