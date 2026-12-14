; Declares of cool_ names the runtime does not define, one an entry that never
; existed and one a misspelling, beside a declare that agrees with its definition.
; irlint declsig must report both names.
declare void @cool_no_such_entry(ptr, i64)
declare i64 @cool_str_eqq(ptr, ptr)
declare i64 @cool_str_eq_n(ptr, i64, ptr, i64)
declare i64 @strlen(ptr)
