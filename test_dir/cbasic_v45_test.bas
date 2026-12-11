10 PRINT "=== Testing cbasic v4.5 Improvements ==="
20 ' 1. Recursion and activation frames
30 FUNCTION Fact(n)
40   IF n <= 1 THEN Fact = 1 ELSE temp = Fact(n - 1) : Fact = n * temp
50 END FUNCTION
60 PRINT "Factorial 5 ="; Fact(5)

70 ' 2. SELECT CASE
80 x = 7
90 SELECT CASE x
100   CASE 1 TO 3
110     PRINT "Range 1-3"
120   CASE 4 TO 10
130     PRINT "SELECT CASE range: SUCCESS"
140   CASE ELSE
150     PRINT "Other"
160 END SELECT

170 ' 3. CONST
180 CONST APP_VERSION = 4.5
190 PRINT "CONST APP_VERSION ="; APP_VERSION

200 ' 4. Arrays: REDIM, LBOUND, UBOUND
210 DIM arr(4)
220 arr(0) = 100 : arr(4) = 400
230 PRINT "Initial UBOUND ="; UBOUND(arr); "LBOUND ="; LBOUND(arr)
240 REDIM PRESERVE arr(8)
250 PRINT "Resized UBOUND ="; UBOUND(arr); "arr(0) preserved ="; arr(0)

260 ' 5. FREEFILE
270 f = FREEFILE
280 PRINT "FREEFILE returned channel:"; f

290 ' 6. MID$ statement assignment
300 msg$ = "Hello World"
310 MID$(msg$, 7, 5) = "Basic"
320 PRINT "MID$ assignment result: "; msg$

330 ' 7. EXIT WHILE
340 count = 0
350 WHILE count < 100
360   count = count + 1
370   IF count = 5 THEN EXIT WHILE
380 WEND
390 PRINT "EXIT WHILE stopped at count:"; count

400 ' 8. ENVIRON$ and SHELL / EXEC$
410 osName$ = ENVIRON$("OS")
420 PRINT "ENVIRON$(OS) = "; osName$
430 echoOut$ = EXEC$("cmd /c echo HelloFromExec")
440 PRINT "EXEC$ result: "; TRIM$(echoOut$)

450 ' 9. JSON array helpers
460 testJson$ = "[10, 20, 30, 40]"
470 PRINT "JSON_LEN ="; JSON_LEN(testJson$)
480 PRINT "JSON_GET_AT$(2) = "; JSON_GET_AT$(testJson$, 2)

490 ' 10. Micro-SQL database with WHERE and UPDATE
500 db = DB_OPEN("test_v45.db")
510 r = DB_EXEC(db, "CREATE TABLE users (id, name, role)")
520 r = DB_EXEC(db, "INSERT INTO users VALUES ('1', 'Alice', 'admin')")
530 r = DB_EXEC(db, "INSERT INTO users VALUES ('2', 'Bob', 'guest')")
540 qAll$ = DB_QUERY$(db, "SELECT * FROM users")
550 PRINT "All users: "; qAll$
560 qWhere$ = DB_QUERY$(db, "SELECT name, role FROM users WHERE id = '1'")
570 PRINT "WHERE id = '1': "; qWhere$
580 r = DB_EXEC(db, "UPDATE users SET role = 'developer' WHERE name = 'Bob'")
590 qUpdated$ = DB_QUERY$(db, "SELECT * FROM users WHERE role = 'developer'")
600 PRINT "Updated Bob: "; qUpdated$
610 r = DB_CLOSE(db)

620 PRINT "=== All Tests Completed Successfully ==="
