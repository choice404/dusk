; Calls whose operand types agree with their callees but whose passing attributes do
; not: a byval and an sret of another struct type, and an extension of the other
; sign. clang accepts the module; irlint callsig must report all four. The call
; through a register is outside callsig and is not counted.
%A = type { i64, i64, i64 }
%B = type { i64, i64, i64, i64, i64 }
declare void @ext(ptr byval(%B) align 8)
declare void @ext2(ptr sret(%B) align 8)
declare void @sx(i8 signext)
define internal void @takes(ptr byval(%B) align 8 %p) {
  ret void
}
define internal { ptr } @tgt(ptr %env, { ptr } %s) {
  ret { ptr } %s
}
define internal void @user(ptr %fp) {
  %slot = alloca %A
  call void @ext(ptr byval(%A) align 8 %slot)
  call void @ext2(ptr sret(%A) align 8 %slot)
  call void @takes(ptr byval(%A) align 8 %slot)
  call void @sx(i8 zeroext 200)
  %r = call ptr %fp(ptr null, ptr null)
  ret void
}
define i32 @main() {
  call void @user(ptr @tgt)
  ret i32 0
}
