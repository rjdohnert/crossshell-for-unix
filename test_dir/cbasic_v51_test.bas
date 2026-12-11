10 PRINT "=== Testing cbasic v5.1 Advanced Syntax Features ==="
20 PRINT

' --- 1. Testing User-Defined Types (TYPE ... END TYPE) ---
30 PRINT "--- 1. Testing User-Defined Types (TYPE...END TYPE) ---"
40 TYPE Point
50     x AS LONG
60     y AS LONG
70 END TYPE

80 DIM pt AS Point
90 pt.x = 100
100 pt.y = 200
110 PRINT "pt.x = "; pt.x; " pt.y = "; pt.y
120 IF pt.x = 100 AND pt.y = 200 THEN PRINT "Scalar UDT field access: SUCCESS" ELSE PRINT "Scalar UDT field access: FAIL"

130 ' Struct copy value semantics
140 pt2 = pt
150 pt2.x = 999
160 PRINT "pt2.x = "; pt2.x; " original pt.x = "; pt.x
170 IF pt2.x = 999 AND pt.x = 100 THEN PRINT "Struct copy isolation: SUCCESS" ELSE PRINT "Struct copy isolation: FAIL"

180 ' Array of UDTs
190 DIM pts(3) AS Point
200 pts(0).x = 10: pts(0).y = 20
210 pts(1).x = 30: pts(1).y = 40
220 PRINT "pts(0): "; pts(0).x; ", "; pts(0).y
230 PRINT "pts(1): "; pts(1).x; ", "; pts(1).y
240 IF pts(0).x = 10 AND pts(1).y = 40 THEN PRINT "Array of UDTs: SUCCESS" ELSE PRINT "Array of UDTs: FAIL"

250 PRINT
260 ' --- 2. Testing Explicit Type Declarations via AS ---
270 PRINT "--- 2. Testing Explicit Type Declarations via AS ---"
280 DIM count AS INTEGER, label AS STRING, ratio AS DOUBLE, active AS BOOLEAN
290 count = 42
300 label = "Items Processed"
310 ratio = 3.14159
320 active = TRUE
330 PRINT "Typed vars: "; label; " = "; count; " ratio="; ratio; " active="; active
340 IF count = 42 AND active = TRUE THEN PRINT "Explicit typed declarations: SUCCESS" ELSE PRINT "Explicit typed declarations: FAIL"

350 SUB FormatInfo(id AS LONG, title AS STRING)
360     PRINT "SUB received: #"; id; " - "; title
370 END SUB

380 FUNCTION AddNums&(a AS LONG, b AS LONG) AS LONG
390     AddNums& = a + b
400 END FUNCTION

410 CALL FormatInfo(101, "Server Diagnostic")
420 sum& = AddNums&(500, 250)
430 PRINT "FUNCTION AddNums&(500, 250) = "; sum&
440 IF sum& = 750 THEN PRINT "Typed SUB/FUNCTION signatures: SUCCESS" ELSE PRINT "Typed SUB/FUNCTION signatures: FAIL"

450 PRINT
460 ' --- 3. Testing FOR EACH Iteration ---
470 PRINT "--- 3. Testing FOR EACH Iteration ---"

480 ' A. Iteration over JSON Array
490 jsonList$ = "[{""name"": ""Alice""}, {""name"": ""Bob""}, {""name"": ""Charlie""}]"
500 countJson = 0
510 FOR EACH user$ IN jsonList$
520     countJson = countJson + 1
530     PRINT "  User "; countJson; ": "; JSON_GET$(user$, "name")
540 NEXT user$
550 IF countJson = 3 THEN PRINT "FOR EACH over JSON Array: SUCCESS" ELSE PRINT "FOR EACH over JSON Array: FAIL"

560 ' B. Iteration over Comma-Delimited List
570 fruits$ = "Apple, Banana, Cherry, Date"
580 fruitCount = 0
590 FOR EACH f$ IN fruits$
600     fruitCount = fruitCount + 1
610     PRINT "  Fruit "; fruitCount; ": "; f$
620 NEXT f$
630 IF fruitCount = 4 THEN PRINT "FOR EACH over comma-delimited string: SUCCESS" ELSE PRINT "FOR EACH over comma-delimited string: FAIL"

640 ' C. Iteration over BASIC Array
650 DIM colors$(2)
660 colors$(0) = "Red"
670 colors$(1) = "Green"
680 colors$(2) = "Blue"
690 colorCount = 0
700 FOR EACH c$ IN colors$
710     colorCount = colorCount + 1
720     PRINT "  Color "; colorCount; ": "; c$
730 NEXT c$
740 IF colorCount = 3 THEN PRINT "FOR EACH over BASIC Array: SUCCESS" ELSE PRINT "FOR EACH over BASIC Array: FAIL"

750 ' D. EXIT FOR in FOR EACH
760 earlyCount = 0
770 FOR EACH item$ IN "one, two, three, four, five"
780     earlyCount = earlyCount + 1
790     IF item$ = "three" THEN EXIT FOR
800 NEXT item$
810 PRINT "Early exit count: "; earlyCount
820 IF earlyCount = 3 THEN PRINT "EXIT FOR inside FOR EACH: SUCCESS" ELSE PRINT "EXIT FOR inside FOR EACH: FAIL"

830 PRINT
840 PRINT "=== All Advanced Syntax Tests Completed Successfully ==="
