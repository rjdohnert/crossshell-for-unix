10 PRINT "=== 1. Testing EXEC as statement ==="
20 EXEC "echo Statement EXEC without parens works!"
30 EXEC("echo Statement EXEC with parens works!")
40 PRINT "=== 2. Testing variable named EXEC (regression test) ==="
50 EXEC = 100
60 y = EXEC + 25
70 PRINT "EXEC var value="; EXEC; " y="; y
80 PRINT "=== 3. Testing EXEC$ output capture ==="
90 out$ = EXEC$("echo captured output")
100 PRINT "Captured: ["; out$; "]"
110 PRINT "=== 4. Testing Array DoS limit ==="
120 ON ERROR GOTO 200
130 DIM huge(999999999)
140 PRINT "ERROR: Should have failed"
150 GOTO 300
200 PRINT "Caught expected array limit: ["; ERR$; "]"
210 RESUME 300
300 PRINT "ALL TESTS COMPLETED SUCCESSFULLY"
