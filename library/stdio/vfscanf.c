/*
 * $Id: stdio_vfscanf.c,v 1.22 2015-04-24 13:00:12 clib4devs Exp $
*/

/*#define DEBUG*/

#ifndef _STDIO_HEADERS_H
#include "stdio_headers.h"
#endif /* _STDIO_HEADERS_H */

#ifndef _LOCALE_HEADERS_H
#include "locale_headers.h"
#endif /* _LOCALE_HEADERS_H */

#ifndef _CTYPE_HEADERS_H
#include "ctype_headers.h"
#endif /* _CTYPE_HEADERS_H */

#if !defined(_MATH_HEADERS_H)
#include "math_headers.h"
#endif /* !_MATH_HEADERS_H */

int
vfscanf(FILE *stream, const char *format, va_list arg) {
    enum parameter_size_t {
        parameter_size_byte,
        parameter_size_long,
        parameter_size_short,
        parameter_size_size_t,
        parameter_size_ptrdiff_t,
        parameter_size_long_long,
        parameter_size_long_double,
        parameter_size_intmax_t,
        parameter_size_default
    };

    enum parameter_size_t parameter_size;
    int total_num_chars_read = 0;
    int num_chars_processed;
    BOOL assignment_suppressed;
    BOOL item_missing;
    int item_start;
    int maximum_field_width;
    int result = EOF;
    int num_conversions = 0;
    int num_assignments = 0;
    int conversion_type;
    int c;
    struct _clib4 *__clib4 = __CLIB4;

    ENTER();

    assert(stream != NULL && format != NULL);

    if (stream == NULL || format == NULL) {
        __set_errno(EFAULT);
        RETURN(result);
        return result;
    }

    __flockfile_r(__clib4, stream);

    if (__fgetc_check(__clib4, stream) < 0)
        goto out;

    /* Just so we can detect errors and tell them apart from
       an 'end of file' condition. */
    __clearerr_r(__clib4, stream);

    while ((c = (*(unsigned char *) format)) != '\0') {
        D(("next format character is '%lc'", c));

        if (isspace(c)) {
            /* Skip all blank spaces in the stream. */
            format++;

            while ((c = __getc(__clib4, stream)) != EOF) {
                if (isspace(c)) {
                    total_num_chars_read++;
                } else {
                    /* End of the white space; we push the last
                     * character read back into the stream.
                     */
                    if (__ungetc_r(__clib4, c, stream) == EOF)
                        goto out;

                    /* Resume scanning. */
                    break;
                }
            }

            if (c == EOF) {
                SHOWMSG("end of file");

                /* Hit the end of the stream? */
                if (num_conversions == 0)
                    goto out;

                /* Finished... */
                break;
            }

            /* Resume scanning. */
            continue;
        } else if (c != '%') {
            int d;

            SHOWMSG("next character must match exactly");

            /* Match the next character in the stream. */
            format++;

            d = __getc(__clib4, stream);
            if (d == EOF) {
                SHOWMSG("end of file");

                /* Hit the end of the stream. */
                if (num_conversions == 0)
                    goto out;

                break;
            } else if (c == d) {
                SHOWMSG("it matches");

                total_num_chars_read++;
            } else {
                SHOWMSG("it does not match");

                if (__ungetc_r(__clib4, d, stream) == EOF)
                    goto out;

                break;
            }

            /* Resume scanning. */
            continue;
        }

        format++;

        c = (*format);

        if (c == '*') {
            /* If the first letter of the format specification
             * is an asterisk, no output will be produced for
             * this parameter.
             */
            assignment_suppressed = TRUE;

            format++;

            c = (*format);
        } else {
            assignment_suppressed = FALSE;
        }

        maximum_field_width = -1;

        if ('0' <= c && c <= '9') {
            int next_sum;
            int sum = 0;

            /* This could be the field width specification. */
            while (TRUE) {
                c = (*format);

                if ('0' <= c && c <= '9') {
                    next_sum = (10 * sum) + c - '0';
                    if (next_sum < sum) /* overflow? */
                        break;

                    sum = next_sum;
                    format++;
                } else {
                    break;
                }
            }

            maximum_field_width = sum;
        } else if (c == '\0') {
            /* And that's the end of the string. */
            break;
        }

        c = (*format);

        if (c == 'h') {
            /* Parameter is a short integer. */
            parameter_size = parameter_size_short;

            SHOWMSG("short integer");

            format++;
        } else if (c == 'j') {
            parameter_size = parameter_size_intmax_t;

            SHOWMSG("largest integer");

            format++;
        } else if (c == 'l') {
            /* Parameter is a long integer or a double precision floating point value. */
            parameter_size = parameter_size_long;

            SHOWMSG("long integer");

            format++;
        } else if (c == 'L') {
            /* Parameter is a long double floating point value. */
            parameter_size = parameter_size_long_double;

            SHOWMSG("long double");

            format++;
        } else if (c == 't') {
            parameter_size = parameter_size_ptrdiff_t;

            SHOWMSG("pointer difference");

            format++;
        } else if (c == 'z') {
            parameter_size = parameter_size_size_t;

            SHOWMSG("size");

            format++;
        } else if (c == '\0') {
            /* And that's the end of the string. */
            break;
        } else {
            /* Parameter is a long integer or a single precision floating point value. */
            parameter_size = parameter_size_default;

            SHOWMSG("default");
        }

        /* Now for the conversion type. */
        c = (*format);
        if (c == '\0')
            break;

        D(("c = '%lc'", c));

        /* Check for long long parameters. */
        if (parameter_size == parameter_size_long && c == 'l') {
            SHOWMSG("this is a long long parameter");

            parameter_size = parameter_size_long_long;

            format++;

            /* The conversion type follows. */
            c = (*format);
            if (c == '\0')
                break;
        }

        /* Check for byte parameters. */
        if (parameter_size == parameter_size_short && c == 'h') {
            parameter_size = parameter_size_byte;

            SHOWMSG("byte-sized integer");

            format++;

            /* The conversion type follows. */
            c = (*format);
            if (c == '\0')
                break;
        }

        switch (c) {
            /* It's a pointer. */
            case 'p':
            case 'X':    /* unsigned integer in hexadecimal format */
                conversion_type = 'x';
                format++;
                break;

                /* It's a floating point number. */
            case 'a':
            case 'A':
            case 'e':
            case 'E':
            case 'f':
            case 'F':
            case 'g':
            case 'G':

                conversion_type = 'f';
                format++;
                break;

            case 'c':    /* character(s) */
            case 'd':    /* signed integer */
            case 'i':    /* signed integer in decimal, octal or hexadecimal format */
            case 'n':    /* number of characters processed */
            case 'o':    /* integer (octal) */
            case 's':    /* string */
            case 'u':    /* unsigned integer */
            case 'x':    /* unsigned integer in hexadecimal format */
            case '%':    /* the % character */
            case '[':    /* a range of characters */

                conversion_type = c;
                format++;
                break;

            default:

                /* Must be something else */
                continue;
        }

        /* Skip any initial whitespace characters. Exceptions are %c, %n and %[. */
        if (conversion_type != 'c' &&
            conversion_type != 'n' &&
            conversion_type != '[') {
            while ((c = __getc(__clib4, stream)) != EOF) {
                if (isspace(c)) {
                    total_num_chars_read++;
                } else {
                    /* End of the white space; we push the last
                     * character read back into the stream.
                     */
                    if (__ungetc_r(__clib4, c, stream) == EOF)
                        goto out;

                    /* Proceed with the conversion operation. */
                    break;
                }
            }
        }

        num_chars_processed = 0;
        item_missing = FALSE;
        item_start = total_num_chars_read;

        D(("conversion type = '%lc'", c));

        if (conversion_type == 'c') {
            char *c_ptr;
            int i;

            /* The maximum field width is actually the number
             * of characters that should be read. Default is
             * 1 character.
             */
            if (maximum_field_width < 0)
                maximum_field_width = 1;

            if (NOT assignment_suppressed) {
                VA_ASSERT_NOT_NULL(arg);

                if (VA_LIST_IS_NULL(arg)) {
                    __set_errno(EFAULT);
                    goto out;
                }

                c_ptr = va_arg(arg,
                char *);

                assert(c_ptr != NULL);

                if (c_ptr == NULL) {
                    __set_errno(EFAULT);
                    goto out;
                }
            } else {
                c_ptr = NULL;
            }

            for (i = 0; i < maximum_field_width; i++) {
                c = __getc(__clib4, stream);
                if (c == EOF) {
                    /* Bail out if we hit the end of the stream. */
                    if (num_conversions == 0)
                        goto out;

                    break;
                }

                total_num_chars_read++;

                if (NOT assignment_suppressed)
                    (*c_ptr++) = c;

                num_chars_processed++;
            }

            /* Did we read as many characters as we wanted? */
            if (num_chars_processed != maximum_field_width) {
                if (num_chars_processed > 0)
                    break;

                item_missing = TRUE;
            } else {
                if (NOT assignment_suppressed)
                    num_assignments++;

                num_conversions++;
            }
        } else if (conversion_type == 'f') {
            long double sum = 0.0;
            BOOL is_negative = FALSE;
            BOOL have_number = FALSE; /* a keyword, or at least one digit */
            void *next_parameter = NULL;

            /* Pick up the pointer for the result. Nothing is stored through
               it before the conversion has succeeded: a failed conversion
               leaves the object as it was. */
            if (NOT assignment_suppressed) {
                VA_ASSERT_NOT_NULL(arg);

                if (VA_LIST_IS_NULL(arg)) {
                    __set_errno(EFAULT);
                    goto out;
                }

                if (parameter_size == parameter_size_default) {
                    SHOWMSG("short format (float)");

                    next_parameter = va_arg(arg,
                    float *);
                } else if (parameter_size == parameter_size_long) {
                    SHOWMSG("long format (double)");

                    next_parameter = va_arg(arg,
                    double *);
                } else {
                    SHOWMSG("extended format (long double)");

                    next_parameter = va_arg(arg, long double * );
                }

                assert(next_parameter != NULL);

                if (next_parameter == NULL) {
                    __set_errno(EFAULT);
                    goto out;
                }
            }

            if (maximum_field_width != 0) {
                c = __getc(__clib4, stream);
                if (c != EOF) {
                    /* Skip the sign. */
                    if (c == '-') {
                        SHOWMSG("negative floating point number");

                        is_negative = 1;

                        total_num_chars_read++;

                        if (maximum_field_width > 0)
                            maximum_field_width--;
                    } else if (c == '+') {
                        SHOWMSG("ignoring positive sign");

                        total_num_chars_read++;

                        if (maximum_field_width > 0)
                            maximum_field_width--;
                    } else {
                        D(("first character '%lc' is not a sign", c));

                        /* It's not a sign; reread this later. */
                        if (__ungetc_r(__clib4, c, stream) == EOF) {
                            SHOWMSG("couldn't push this character back");
                            goto out;
                        }
                    }
                }
            }

            /* Now it gets complicated. We need to pick up a keyword
                such as "inf", "infinity" or "nan" if it's present.
                This is tricky because we won't be able to push all
                the characters back we read during scanning. */
            if (maximum_field_width != 0) {
                const char infinity_string[] = "infinity";
                const char infinity_nan[] = "nan";
                char chars_read_so_far[80];
                size_t num_chars_read_so_far = 0;
                size_t infinity_match = 0;
                size_t nan_match = 0;

                while (maximum_field_width != 0 && num_chars_read_so_far < sizeof(chars_read_so_far) &&
                       (c = __getc(__clib4, stream)) != EOF) {
                    D(("c = '%lc'", c));

                    if (tolower(c) == infinity_string[infinity_match]) {
                        SHOWVALUE(infinity_match);

                        nan_match = 0;

                        chars_read_so_far[num_chars_read_so_far++] = c;
                        if (maximum_field_width > 0)
                            maximum_field_width--;

                        /* Did we match the complete word? */
                        infinity_match++;
                        if (infinity_match == sizeof(infinity_string) - 1) {
                            SHOWMSG("we have a match for infinity");
                            break;
                        }
                    } else if (infinity_match == 3) /* Did we match the "inf" of "infinity"? */
                    {
                        SHOWVALUE(infinity_match);

                        nan_match = 0;

                        if (__ungetc_r(__clib4, c, stream) == EOF) {
                            SHOWMSG("couldn't push this character back");
                            goto out;
                        }

                        SHOWMSG("we have a match for inf");
                        break;
                    } else if (tolower(c) == infinity_nan[nan_match]) {
                        SHOWVALUE(nan_match);

                        infinity_match = 0;

                        chars_read_so_far[num_chars_read_so_far++] = c;
                        if (maximum_field_width > 0)
                            maximum_field_width--;

                        /* Did we match the complete word? */
                        nan_match++;
                        if (nan_match == sizeof(infinity_nan) - 1) {
                            SHOWMSG("we have a match for nan");

                            /* Check for the () to follow the nan. */
                            if (maximum_field_width != 0 && num_chars_read_so_far < sizeof(chars_read_so_far) &&
                                (c = __getc(__clib4, stream)) != EOF) {
                                /* Is this the opening parenthesis of the "nan()" keyword? */
                                if (c == '(') {
                                    SHOWMSG("there's something following the nan");

                                    nan_match++;

                                    if (maximum_field_width > 0)
                                        maximum_field_width--;

                                    /* Look for the closing parenthesis. */
                                    while (maximum_field_width != 0 && (c = __getc(__clib4, stream)) != EOF) {
                                        nan_match++;

                                        if (maximum_field_width > 0)
                                            maximum_field_width--;

                                        if (c == ')')
                                            break;
                                    }
                                } else {
                                    if (__ungetc_r(__clib4, c, stream) == EOF) {
                                        SHOWMSG("couldn't push this character back");
                                        goto out;
                                    }
                                }
                            }

                            break;
                        }
                    } else {
                        SHOWMSG("we didn't find a match for infinity/nan");

                        nan_match = infinity_match = 0;

                        if (__ungetc_r(__clib4, c, stream) == EOF) {
                            SHOWMSG("couldn't push this character back");
                            goto out;
                        }

                        maximum_field_width += num_chars_read_so_far;

                        /* Let's try our best here... */
                        while (num_chars_read_so_far > 0)
                            __ungetc_r(__clib4, chars_read_so_far[--num_chars_read_so_far], stream);

                        break;
                    }
                }

                SHOWVALUE(infinity_match);

                if (infinity_match >= 3) {
                    SHOWMSG("infinity");

                    sum = INFINITY;

                    /* The sign and the white space before the keyword
                       are already part of the count. */
                    num_chars_processed = infinity_match;
                    have_number = TRUE;
                    total_num_chars_read += infinity_match;
                } else if (nan_match >= 3) {
                    SHOWMSG("not a number");

                    sum = NAN;

                    num_chars_processed = nan_match;
                    have_number = TRUE;
                    total_num_chars_read += nan_match;
                }
            }

            /* If we didn't find a keyword above, collect the characters of
               a number and leave their conversion to strtod(), which rounds
               correctly and knows the hexadecimal notation. */
            if (num_chars_processed == 0) {
                enum {
                    number_mantissa,
                    number_exponent_sign,
                    number_exponent
                } number_part = number_mantissa;
                char number_buffer[128];
                char *number = number_buffer;
                size_t number_size = sizeof(number_buffer);
                size_t number_len = 0;
                char point[8] = ".";
                BOOL is_hex = FALSE;
                BOOL have_point = FALSE;
                BOOL have_room = TRUE;

                number_buffer[0] = '\0';

                /* strtod() expects the decimal point of the locale. We
                   accept it and the plain old dot, and hand on the one
                   that strtod() looks for. */
                __locale_lock(__clib4);

                if (__clib4->__locale_table[LC_NUMERIC] != NULL) {
                    const char *locale_point = (const char *) __clib4->__locale_table[LC_NUMERIC]->loc_DecimalPoint;

                    if (locale_point[0] != '\0' && strlen(locale_point) < sizeof(point))
                        strcpy(point, locale_point);
                }

                __locale_unlock(__clib4);

                while (have_room && maximum_field_width != 0 && (c = __getc(__clib4, stream)) != EOF) {
                    char ch = (char) c;
                    const char *text = &ch;
                    size_t text_len = 1;
                    BOOL accepted = FALSE;

                    if (number_part == number_mantissa) {
                        if (isdigit(c) || (is_hex && isxdigit(c))) {
                            have_number = accepted = TRUE;
                        } else if (NOT is_hex && NOT have_point && number_len == 1 && number[0] == '0' &&
                                   (c == 'x' || c == 'X')) {
                            /* The prefix of the hexadecimal notation: the
                               number needs a hexadecimal digit now. */
                            is_hex = accepted = TRUE;
                            have_number = FALSE;
                        } else if (NOT have_point && (c == '.' || c == (unsigned char) point[0])) {
                            text = point;
                            text_len = strlen(point);

                            have_point = accepted = TRUE;
                        } else if (have_number && (is_hex ? (c == 'p' || c == 'P') : (c == 'e' || c == 'E'))) {
                            number_part = number_exponent_sign;

                            accepted = TRUE;
                        }
                    } else if (number_part == number_exponent_sign) {
                        if (c == '-' || c == '+' || isdigit(c)) {
                            number_part = number_exponent;

                            accepted = TRUE;
                        }
                    } else {
                        if (isdigit(c))
                            accepted = TRUE;
                    }

                    if (NOT accepted) {
                        /* It's not part of the number; reread this later. */
                        if (__ungetc_r(__clib4, c, stream) == EOF) {
                            SHOWMSG("couldn't push this character back");

                            if (number != number_buffer)
                                free(number);

                            goto out;
                        }

                        break;
                    }

                    /* Make room for more characters if there are that many. */
                    if (number_len + text_len + 1 > number_size) {
                        size_t new_size = 2 * number_size;
                        char *new_number;

                        if (number == number_buffer) {
                            new_number = malloc(new_size);
                            if (new_number != NULL)
                                memcpy(new_number, number, number_len + 1);
                        } else {
                            new_number = realloc(number, new_size);
                        }

                        if (new_number == NULL) {
                            have_room = FALSE;
                        } else {
                            number = new_number;
                            number_size = new_size;
                        }
                    }

                    if (have_room) {
                        memcpy(&number[number_len], text, text_len);
                        number_len += text_len;
                        number[number_len] = '\0';
                    }

                    total_num_chars_read++;
                    num_chars_processed++;

                    if (maximum_field_width > 0)
                        maximum_field_width--;
                }

                if (NOT have_room) {
                    if (number != number_buffer)
                        free(number);

                    __set_errno(ENOMEM);
                    goto out;
                }

                /* What was collected has to be a number as a whole: a
                   prefix or an exponent that nothing follows is none. */
                if (have_number) {
                    char *number_end;

                    if (parameter_size == parameter_size_default)
                        sum = strtof(number, &number_end);
                    else if (parameter_size == parameter_size_long)
                        sum = strtod(number, &number_end);
                    else
                        sum = strtold(number, &number_end);

                    if (number_end != &number[number_len])
                        have_number = FALSE;
                }

                if (number != number_buffer)
                    free(number);
            }

            SHOWMSG("conversion finished..");

            /* A decimal point, a sign or an exponent alone is no number:
               the mantissa needs a digit. */
            if (have_number) {
                if (NOT assignment_suppressed) {
                    if (is_negative)
                        sum = (-sum);

                    if (parameter_size == parameter_size_default) {
                        *((float *) next_parameter) = sum;
                    } else if (parameter_size == parameter_size_long) {
                        *((double *) next_parameter) = sum;
                    } else {
                        *((long double *) next_parameter) = sum;
                    }

                    num_assignments++;

                    D(("number of assignments = %ld\n", num_assignments));
                }

                num_conversions++;

                D(("number of conversions = %ld\n", num_conversions));
            } else {
                SHOWMSG("no characters were actually processed");

                item_missing = TRUE;
            }
        } else if (conversion_type == 'd' ||
                   conversion_type == 'i' ||
                   conversion_type == 'o' ||
                   conversion_type == 'u' ||
                   conversion_type == 'x') {
            long long next_sum;
            long long sum = 0;
            BOOL is_negative = FALSE;
            int radix;
            void *next_parameter = NULL;

            /* Pick up the pointer for the result. Nothing is stored through
               it before the conversion has succeeded: a failed conversion
               leaves the object as it was. */
            if (NOT assignment_suppressed) {
                VA_ASSERT_NOT_NULL(arg);

                if (VA_LIST_IS_NULL(arg)) {
                    __set_errno(EFAULT);
                    goto out;
                }

                if (parameter_size == parameter_size_short) {
                    next_parameter = va_arg(arg,
                    short *);
                } else if (parameter_size == parameter_size_byte) {
                    next_parameter = va_arg(arg,
                    char *);
                } else {
                    if (parameter_size == parameter_size_long_long || parameter_size == parameter_size_intmax_t)
                        next_parameter = va_arg(arg,
                    long long *);
                    else
                    next_parameter = va_arg(arg,
                    int *);
                }

                assert(next_parameter != NULL);

                if (next_parameter == NULL) {
                    __set_errno(EFAULT);
                    goto out;
                }
            }

            /* Chose a base according to the conversion to be
               expected. For the 'x' and 'i' we examine the
               incoming data rather than commit ourselves to
               a peculiar data format now. */
            if (conversion_type == 'd' || conversion_type == 'u')
                radix = 10;
            else if (conversion_type == 'o')
                radix = 8;
            else
                radix = 0;

            if (maximum_field_width != 0) {
                c = __getc(__clib4, stream);
                if (c == '-' || c == '+') {
                    /* Skip the sign. The prefix of the base may follow it. */
                    if (c == '-')
                        is_negative = TRUE;

                    total_num_chars_read++;

                    if (maximum_field_width > 0)
                        maximum_field_width--;

                    if (maximum_field_width != 0)
                        c = __getc(__clib4, stream);
                    else
                        c = EOF;
                }

                if (c != EOF) {
                    if (c == '0') {
                        /* Keep the leading zero. */
                        total_num_chars_read++;
                        num_chars_processed++;

                        if (maximum_field_width > 0)
                            maximum_field_width--;

                        if (radix == 0 && maximum_field_width != 0) {
                            /* This could be an octal number, the
                             * '0x' prefix or just a zero.
                             */
                            c = __getc(__clib4, stream);

                            /* This takes care of the '0x' prefix for hexadecimal
                               numbers ('%x') and also picks the right type of
                               data for the '%i' type. */
                            if ((c == 'x' || c == 'X') && (conversion_type == 'x' || conversion_type == 'i')) {
                                /* It's the hex prefix. */
                                radix = 16;

                                /* The preceding '0' was part of the
                                   hex prefix. So we don't really know
                                   the number yet. */
                                num_chars_processed--;

                                total_num_chars_read++;

                                if (maximum_field_width > 0)
                                    maximum_field_width--;
                            } else if (isdigit(c) && (conversion_type ==
                                                      'i')) /* This could be the octal prefix for the '%i' format. */
                            {
                                /* The preceding '0' was part of the
                                   octal prefix. So we don't really know
                                   the number yet. */
                                num_chars_processed--;

                                /* It's an octal number. */
                                radix = 8;

                                /* Process the rest later. */
                                if (__ungetc_r(__clib4, c, stream) == EOF)
                                    goto out;
                            } else if (c != EOF) {
                                /* It's something else; put it back. */
                                if (__ungetc_r(__clib4, c, stream) == EOF)
                                    goto out;
                            }
                        }
                    } else {
                        if (__ungetc_r(__clib4, c, stream) == EOF)
                            goto out;
                    }
                }
            }

            /* Pick a base if none has been chosen yet. */
            if (radix == 0) {
                if (conversion_type == 'x')
                    radix = 16;
                else
                    radix = 10;
            }

            if (maximum_field_width != 0) {
                int digit;

                while (maximum_field_width != 0 && (c = __getc(__clib4, stream)) != EOF) {
                    /* Is this a digit or hexadecimal value? */
                    if ('0' <= c && c <= '9')
                        digit = c - '0';
                    else if ('a' <= c && c <= 'f')
                        digit = c - 'a' + 10;
                    else if ('A' <= c && c <= 'F')
                        digit = c - 'A' + 10;
                    else
                        digit = radix;

                    /* Is this a valid digit? */
                    if (digit >= radix) {
                        SHOWMSG("digit is larger than radix");

                        if (__ungetc_r(__clib4, c, stream) == EOF)
                            goto out;

                        break;
                    }

                    next_sum = (radix * sum) + digit;

                    if (parameter_size == parameter_size_long_long || parameter_size == parameter_size_intmax_t) {
                        if ((unsigned long long) next_sum < (unsigned long long) sum) /* overflow? */
                        {
                            SHOWMSG("overflow!");

                            /* Put this back. */
                            if (__ungetc_r(__clib4, c, stream) == EOF)
                                goto out;

                            break;
                        }
                    } else if ((unsigned int) next_sum < (unsigned int) sum) /* overflow? */
                    {
                        SHOWMSG("overflow!");

                        /* Put this back. */
                        if (__ungetc_r(__clib4, c, stream) == EOF)
                            goto out;

                        break;
                    }

                    total_num_chars_read++;
                    num_chars_processed++;

                    sum = next_sum;

                    if (maximum_field_width > 0)
                        maximum_field_width--;
                }
            }

            if (num_chars_processed > 0) {
                if (NOT assignment_suppressed) {
                    if (is_negative)
                        sum = (-sum);

                    if (parameter_size == parameter_size_short) {
                        *((short *) next_parameter) = sum;
                    } else if (parameter_size == parameter_size_byte) {
                        *((char *) next_parameter) = sum;
                    } else {
                        if (parameter_size == parameter_size_long_long || parameter_size == parameter_size_intmax_t)
                            *((long long *) next_parameter) = sum;
                        else
                            *((int *) next_parameter) = sum;
                    }

                    num_assignments++;
                }

                num_conversions++;
            } else {
                item_missing = TRUE;
            }
        } else if (conversion_type == 's') {
            char *s_ptr;

            if (NOT assignment_suppressed) {
                VA_ASSERT_NOT_NULL(arg);

                if (VA_LIST_IS_NULL(arg)) {
                    __set_errno(EFAULT);
                    goto out;
                }

                s_ptr = va_arg(arg,
                char *);

                assert(s_ptr != NULL);

                if (s_ptr == NULL) {
                    __set_errno(EFAULT);
                    goto out;
                }
            } else {
                s_ptr = NULL;
            }

            if (maximum_field_width != 0) {
                while (maximum_field_width != 0 && (c = __getc(__clib4, stream)) != EOF) {
                    /* Blank spaces stop the conversion process. */
                    if (isspace(c)) {
                        if (__ungetc_r(__clib4, c, stream) == EOF)
                            goto out;

                        break;
                    }

                    total_num_chars_read++;
                    num_chars_processed++;

                    if (NOT assignment_suppressed) {
                        (*s_ptr++) = c;
                        (*s_ptr) = '\0';
                    }

                    if (maximum_field_width > 0)
                        maximum_field_width--;
                }
            }

            if (num_chars_processed > 0) {
                if (NOT assignment_suppressed)
                    num_assignments++;

                num_conversions++;
            } else {
                item_missing = TRUE;
            }
        } else if (conversion_type == 'n') {
            if (NOT assignment_suppressed) {
                VA_ASSERT_NOT_NULL(arg);

                if (VA_LIST_IS_NULL(arg)) {
                    __set_errno(EFAULT);
                    goto out;
                }

                if (parameter_size == parameter_size_short) {
                    short *short_ptr;

                    short_ptr = va_arg(arg,
                    short *);

                    assert(short_ptr != NULL);

                    if (short_ptr == NULL) {
                        __set_errno(EFAULT);
                        goto out;
                    }

                    (*short_ptr) = total_num_chars_read;
                } else if (parameter_size == parameter_size_byte) {
                    char *byte_ptr;

                    byte_ptr = va_arg(arg,
                    char *);

                    assert(byte_ptr != NULL);

                    if (byte_ptr == NULL) {
                        __set_errno(EFAULT);
                        goto out;
                    }

                    (*byte_ptr) = total_num_chars_read;
                } else {
                    if (parameter_size == parameter_size_long_long || parameter_size == parameter_size_intmax_t) {
                        long long *int_ptr;

                        int_ptr = va_arg(arg,
                        long long *);

                        assert(int_ptr != NULL);

                        if (int_ptr == NULL) {
                            __set_errno(EFAULT);
                            goto out;
                        }

                        (*int_ptr) = total_num_chars_read;
                    } else {
                        int *int_ptr;

                        int_ptr = va_arg(arg,
                        int *);

                        assert(int_ptr != NULL);

                        if (int_ptr == NULL) {
                            __set_errno(EFAULT);
                            goto out;
                        }

                        (*int_ptr) = total_num_chars_read;
                    }
                }
            }
        } else if (conversion_type == '%') {
            int d;

            /* The directive matches a single '%' in the input. */
            d = __getc(__clib4, stream);
            if (d == EOF) {
                SHOWMSG("end of file");

                /* Hit the end of the stream. */
                if (num_conversions == 0)
                    goto out;

                break;
            } else if (d == '%') {
                total_num_chars_read++;
            } else {
                /* This is not what we expected. We're finished. */
                if (__ungetc_r(__clib4, d, stream) == EOF)
                    goto out;

                break;
            }
        } else if (conversion_type == '[') {
            char *s_ptr;
            char set[256];
            const unsigned char *scanset;
            size_t scanset_length, i;
            int pick;

            if (NOT assignment_suppressed) {
                VA_ASSERT_NOT_NULL(arg);

                if (VA_LIST_IS_NULL(arg)) {
                    __set_errno(EFAULT);
                    goto out;
                }

                s_ptr = va_arg(arg,
                char *);

                assert(s_ptr != NULL);

                if (s_ptr == NULL) {
                    __set_errno(EFAULT);
                    goto out;
                }
            } else {
                s_ptr = NULL;
            }

            c = (*format);
            if (c == '^') {
                /* Accept only characters which are not found in the range. */
                pick = 0;

                format++;
            } else {
                /* Accept only characters which are found in the range. */
                pick = 1;
            }

            memset(set, 1 - pick, sizeof(set));

            /* If the ']' character introduces the range, then
             * it is not considered the range termination character.
             */
            c = (*format);
            if (c == ']') {
                set[c] = pick;

                format++;
            }

            /* Figure out how many characters are in the scanset. */
            scanset = (const unsigned char *) format;

            for (scanset_length = 0;
                 scanset[scanset_length] != '\0' && scanset[scanset_length] != ']'; scanset_length++)
                format++;

            /* We already skipped everything but the right bracket. */
            if ((*format) == ']')
                format++;

            /* Now have a look at the specification. We support a non-standard
               scanf() family feature which permits you to specify ranges of
               characters rather than spelling out each character included in
               the range. */
            for (i = 0; i < scanset_length; i++) {
                c = scanset[i];

                /* Could this be a range? It's not a range if it
                   is the first or the last character in the
                   specification. */
                if (c == '-' && 0 < i && i < scanset_length - 1) {
                    int first, last, j;

                    /* Pick the first and the last character in
                       the range, e.g. for "%[A-Z]" the first would
                       be the 'A' and the 'Z' would be the last. */
                    first = scanset[i - 1];
                    last = scanset[i + 1];

                    /* Everything in the scanset now
                       goes into the set. */
                    for (j = first; j <= last; j++)
                        set[j] = pick;

                    /* Skip the character which marked the
                       end of the range and resume scanning. */
                    i++;

                    continue;
                }

                assert(0 <= c && c <= 255);

                set[c] = pick;
            }

            if (maximum_field_width != 0) {
                while (maximum_field_width != 0 && (c = __getc(__clib4, stream)) != EOF) {
                    assert(0 <= c && c <= 255);

                    /* If the character is not part of the
                     * range we stop further processing.
                     */
                    if (set[c] == 0) {
                        if (__ungetc_r(__clib4, c, stream) == EOF)
                            goto out;

                        break;
                    }

                    if (NOT assignment_suppressed) {
                        (*s_ptr++) = c;
                        (*s_ptr) = '\0';
                    }

                    total_num_chars_read++;
                    num_chars_processed++;

                    if (maximum_field_width > 0)
                        maximum_field_width--;
                }
            }

            if (num_chars_processed > 0) {
                if (NOT assignment_suppressed)
                    num_assignments++;

                num_conversions++;
            } else {
                item_missing = TRUE;
            }
        }

        /* A conversion that found no input item ends the scan. It is an
           input failure when the end of the input came before the first
           character of the item, and the result is EOF if that happens
           before the first conversion. Anything else is a matching
           failure, which includes an item that began (with a sign, say)
           and could not be completed. The directives that follow are not
           carried out. */
        if (item_missing) {
            if (total_num_chars_read == item_start) {
                c = __getc(__clib4, stream);
                if (c == EOF) {
                    if (num_conversions == 0)
                        goto out;
                } else if (__ungetc_r(__clib4, c, stream) == EOF) {
                    goto out;
                }
            }

            break;
        }
    }

    result = num_assignments;

out:

    __funlockfile_r(__clib4, stream);

    RETURN(result);
    return (result);
}
