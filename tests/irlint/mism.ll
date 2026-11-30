; Two calls that spell a bare pointer return against callees that return a struct.
; clang accepts the module under opaque pointers; irlint callsig must report both.
@.s = private unnamed_addr constant [6 x i8] c"hello\00"
declare i32 @puts(ptr)
; A string as a one member struct
define internal { ptr } @R.toString(ptr %self) {
  %a = insertvalue { ptr } undef, ptr @.s, 0
  ret { ptr } %a
}
; A string as a pointer and a length
define internal { ptr, i64 } @R.toString2(ptr %self) {
  %a = insertvalue { ptr, i64 } undef, ptr @.s, 0
  %b = insertvalue { ptr, i64 } %a, i64 5, 1
  ret { ptr, i64 } %b
}
define i32 @main() {
  %slot = alloca i64
  %o1 = call ptr @R.toString(ptr %slot)
  %r1 = call i32 @puts(ptr %o1)
  %o2 = call ptr @R.toString2(ptr %slot)
  %r2 = call i32 @puts(ptr %o2)
  ret i32 0
}
