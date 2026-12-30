import SafetyMargins.ValidateLong
import SafetyMargins.RunValidator
import SafetyMargins.RvvValidate
/-
`validate_utf8` on fewer than 256 bytes, and `validate_utf8_with_counts` on
short inputs, for every kernel.

`transcode_utf8_to_utf16_with_replacement` calls `validate_utf8` on the last
`min_bulk = 256` bytes (src/utf8_to_utf16_with_replacement.inl.h:168) and
converts what it accepts as valid UTF-8. The contract is
`ReplacementRest.VBSpec`: on fewer than 256 bytes it accepts only valid UTF-8.
It is proved here for the validators as each kernel runs them:

* `ShortValidate`: a check is sound when every byte is checked against the
  three bytes before it and nothing is pending at the end (`cover`), in any
  order and with overlaps; the per-byte checks of the kernels (`genE`,
  `armE`, `iceE`); `validate_short`, generic (`shortG`) and x86 (`shortX`).
* `CarriedChecker`: the checkers that carry the last bytes of a block, stale
  after an ASCII block (`PI`).
* `ValidateLong`: `validate_long` and `check_remainder` (`longF`).
* `RunValidator`: `utf8_run_validator` on arm64 and westmere, with the runs of
  characters of one or two, or of one or three bytes (`runVB`), at any length.
* `IcelakeShortValidate`: `find_error_block`, and `single_pass`, below 256
  bytes.
* `RvvValidate`: `rvv_count_valid_utf8` and the scalar validation of the rest.

Only soundness is proved here, which is all the driver needs (when it rejects,
the driver asks `validate_utf8_with_counts`). `ValidateComplete` proves that
the validators also accept all valid input.
Read from the C++: the transcriptions; that `prev<k>` and the loads at `p - k`
give the bytes before each lane; that the ASCII tests are sign-bit tests.
-/
namespace SafetyMargins.ValidateUtf8
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ShortValidate
open SafetyMargins.ReplacementMore (Bytes VRes VSpec scalarV scalarV_spec)
open SafetyMargins.ReplacementRest (VBSpec VSpec2 scalarV_spec2)
open SafetyMargins.Utf8 (w16)
set_option autoImplicit false

/-! ## `validate_utf8` -/

/-- arm64 (src/arm64/implementation.cpp:277-283): `run_validator` from
`min_length = 80`, else `generic_validate_utf8`. -/
def armVB (bs : List Nat) : Bool :=
  if 80 ≤ bs.length then runVB armE 5 2 16 bs
  else genVB (genE true) 16 63 (shortG (genE true) 16) bs

/-- westmere (src/westmere/implementation.cpp:195-212). `aligned_split` splits
nothing below 65536 bytes. -/
def westmereVB (bs : List Nat) : Bool :=
  if bs.length < 64 then decide (bs.length = 0) || shortX 16 bs
  else if 80 ≤ bs.length then runVB (genE false) 1 2 4 bs
  else genVB (genE false) 16 128 (shortX 16) bs

/-- haswell (src/haswell/implementation.cpp:193-210), below the
`min_length = 512` of its `run_validator`. -/
def haswellVB (bs : List Nat) : Bool :=
  if bs.length < 64 then decide (bs.length = 0) || shortX 32 bs
  else genVB (genE false) 32 128 (shortX 32) bs

/-- ppc64 (src/ppc64/implementation.cpp:210-213), lsx
(src/lsx/implementation.cpp:260-263), lasx (src/lasx/implementation.cpp:265-268):
`generic_validate_utf8` with registers of `w` bytes. -/
def genericVB (xm : Bool) (w : Nat) (bs : List Nat) : Bool :=
  genVB (genE xm) w 63 (shortG (genE xm) w) bs

theorem genericVB_spec (xm : Bool) (w : Nat) (hw : w = 16 ∨ w = 32) : VBSpec (genericVB xm w) :=
  fun ys hb _ _ h => genVB_sound (sound_gen xm) (swap_err xm) (by omega)
    (fun bs hb h1 h => shortG_sound (sound_gen xm) w hw bs hb h1 h) ys hb h

theorem armVB_spec : VBSpec armVB := by
  intro ys hb hne hl h
  unfold armVB at h
  split at h
  · rename_i hn; exact runVB_sound sound_arm 5 2 16 hb hn h
  · exact genericVB_spec true 16 (Or.inl rfl) ys hb hne hl h

theorem x86_short {w : Nat} (hw : w = 16 ∨ w = 32) {ys : List Nat} (hb : Bytes ys) (hne : ys ≠ [])
    (h : (decide (ys.length = 0) || shortX w ys) = true) : Valid8 ys := by
  have hp := List.length_pos_iff.mpr hne
  rw [decide_eq_false (by omega), Bool.false_or] at h
  exact shortX_sound w hw ys hb hp h

theorem x86_long {w : Nat} (hw : w = 16 ∨ w = 32) {ys : List Nat} (hb : Bytes ys)
    (h : genVB (genE false) w 128 (shortX w) ys = true) : Valid8 ys :=
  genVB_sound (sound_gen false) (swap_err false) (by omega)
    (fun bs hb h1 h => shortX_sound w hw bs hb h1 h) ys hb h

theorem westmereVB_spec : VBSpec westmereVB := by
  intro ys hb hne _ h
  unfold westmereVB at h
  split at h
  · exact x86_short (Or.inl rfl) hb hne h
  split at h
  · rename_i hn; exact runVB_sound (sound_gen false) 1 2 4 hb hn h
  · exact x86_long (Or.inl rfl) hb h

theorem haswellVB_spec : VBSpec haswellVB := by
  intro ys hb hne _ h
  unfold haswellVB at h
  split at h
  · exact x86_short (Or.inr rfl) hb hne h
  · exact x86_long (Or.inr rfl) hb h

theorem iceVB_spec : VBSpec iceVB := fun _ hb _ hl h => iceVB_sound hb hl h
theorem rvvVB_spec (pick : Nat → Nat) : VBSpec (rvvVB pick) := fun _ hb _ _ h => rvvVB_sound pick hb h

/-! ## `validate_utf8_with_counts` on short inputs -/

/-- `count_short` (src/generic/utf8/validate_utf8_with_counts.h:13-40) for one
register or more: the bytes with `q`, a register at a time, the last register
overlapping, with the bytes before `pos` shifted out of its mask. -/
def cntF (q : Nat → Bool) (w : Nat) (bs : List Nat) : Nat → Nat → Nat
  | 0, _ => 0
  | f + 1, pos =>
    if pos + w < bs.length then ((bs.drop pos).take w).countP q + cntF q w bs f (pos + w)
    else ((bs.drop (bs.length - w)).drop (pos + w - bs.length)).countP q

theorem cntF_eq (q : Nat → Bool) {w : Nat} (h1 : 1 ≤ w) {bs : List Nat} (hw : w ≤ bs.length) :
    ∀ f pos, bs.length - pos < f → pos < bs.length → cntF q w bs f pos = (bs.drop pos).countP q := by
  intro f
  induction f with
  | zero => intro _ h; omega
  | succ f ih =>
    intro pos hf hp
    unfold cntF
    split
    · rw [ih _ (by omega) (by omega), ← List.drop_drop, ← List.countP_append, List.take_append_drop]
    · rw [List.drop_drop, show bs.length - w + (pos + w - bs.length) = pos by omega]

/-- `count_short`; below one register, `swar_tail` counts the same two kinds of
bytes with 64-bit words (:16-21; `LengthsTail.swarTail_eq` is about its model). -/
def countShort (q : Nat → Bool) (w : Nat) (bs : List Nat) : Nat :=
  if bs.length < w then bs.countP q else cntF q w bs (bs.length + 1) 0

theorem countShort_eq (q : Nat → Bool) {w : Nat} (h1 : 1 ≤ w) (bs : List Nat) :
    countShort q w bs = bs.countP q := by
  unfold countShort
  split
  · rfl
  · rw [cntF_eq q h1 (by omega) _ _ (by omega) (by omega), List.drop_zero]

/-- **`generic_validate_utf8_with_counts`** (:91-107) and
`arm_validate_utf8_with_counts` (src/arm64/arm_validate_utf8_with_counts.cpp:112-125):
up to `ms = max_short_length` bytes, `validate_short` and `count_short`; if it
rejects, the scalar validator up to 64 bytes (on arm64 always, as `ms = 63`);
otherwise the long path, `ValidatorSound.vecV`. -/
def cntV (xm : Bool) (w ms : Nat) (short : List Nat → Bool) (bs : List Nat) : VRes :=
  if bs.length ≤ ms then
    if bs.length = 0 then ⟨true, false, 0, 0⟩
    else if short bs then
      ⟨true, false, bs.length, bs.length - countShort (fun b => decide (0x80 ≤ b ∧ b < 0xC0)) w bs +
        countShort (fun b => decide (0xF0 ≤ b)) w bs⟩
    else if bs.length ≤ 64 then scalarV bs else vecV xm bs
  else vecV xm bs

theorem vecV_spec2 (xm : Bool) : VSpec2 (ValidatorSound.vecV xm) := by
  refine ⟨ValidatorSound.vecV_spec xm, fun ys hb hne hok => ?_⟩
  unfold ValidatorSound.vecV at hok ⊢
  by_cases hf : (ValidatorSound.checkAll xm ys).1 = true
  · exfalso
    simp only [hf, ↓reduceIte] at hok
    have h1 := ((ValidatorSound.vecV_spec xm) ys hb hne).1
    unfold ValidatorSound.vecV at h1
    simp only [hf, ↓reduceIte] at h1
    have hv := (h1 hok).1
    have := ValidatorSound.flag_complete xm ys hb hv
    rw [hf] at this; cases this
  · have hf' : (ValidatorSound.checkAll xm ys).1 = false := by simpa using hf
    simp only [hf', Bool.false_eq_true, ↓reduceIte]

/-- **The contract of the driver, short inputs included.** -/
theorem cntV_spec2 (xm : Bool) {w ms : Nat} (hw : 1 ≤ w) {short : List Nat → Bool}
    (hs : ∀ bs, Bytes bs → 1 ≤ bs.length → short bs = true → Valid8 bs) :
    VSpec2 (cntV xm w ms short) := by
  have key : ∀ ys, Bytes ys → ys ≠ [] → cntV xm w ms short ys = vecV xm ys ∨
      cntV xm w ms short ys = scalarV ys ∨
      (Valid8 ys ∧ cntV xm w ms short ys = ⟨true, false, ys.length, L (ys.map w16)⟩) := by
    intro ys hb hne
    have hp := List.length_pos_iff.mpr hne
    unfold cntV
    split
    · rw [ite_eq_right (by omega)]
      split
      · rename_i h
        have hv := hs ys hb hp h
        refine Or.inr (Or.inr ⟨hv, ?_⟩)
        rw [countShort_eq _ hw, countShort_eq _ hw]
        have e := L_w16N ys
        have hc : conts ys ≤ ys.length := List.countP_le_length
        unfold conts fours at e; unfold conts at hc
        congr 1; omega
      split
      · exact Or.inr (Or.inl rfl)
      · exact Or.inl rfl
    · exact Or.inl rfl
  constructor
  · intro ys hb hne
    rcases key ys hb hne with e | e | ⟨hv, e⟩
    · rw [e]; exact (vecV_spec2 xm).1 ys hb hne
    · rw [e]; exact scalarV_spec ys hb hne
    · rw [e]; exact ⟨fun _ => ⟨hv, rfl⟩, fun h => by cases h⟩
  · intro ys hb hne h
    rcases key ys hb hne with e | e | ⟨-, e⟩
    · rw [e] at h ⊢; exact (vecV_spec2 xm).2 ys hb hne h
    · rw [e] at h ⊢; exact scalarV_spec2.2 ys hb hne h
    · rw [e]

/-- arm64, ppc64, lsx, lasx: `max_short_length = 63`. -/
def genericV (xm : Bool) (w : Nat) : List Nat → VRes := cntV xm w 63 (shortG (genE xm) w)
/-- westmere, haswell: `max_short_length = 128`. -/
def x86V (w : Nat) : List Nat → VRes := cntV false w 128 (shortX w)

theorem genericV_spec2 (xm : Bool) (w : Nat) (hw : w = 16 ∨ w = 32) : VSpec2 (genericV xm w) :=
  cntV_spec2 xm (by omega) fun bs hb h1 h => shortG_sound (sound_gen xm) w hw bs hb h1 h
theorem x86V_spec2 (w : Nat) (hw : w = 16 ∨ w = 32) : VSpec2 (x86V w) :=
  cntV_spec2 false (by omega) fun bs hb h1 h => shortX_sound w hw bs hb h1 h

/-! ## The models run

`A`, `é`, `€` and U+1F600, repeated: valid; cut after 1 byte of `€`, or with a
byte dropped: not. The narrow runs of westmere see text of two-byte characters
only. -/

def sample (k : Nat) : List Nat :=
  (List.replicate k [0x41, 0xC3, 0xA9, 0xE2, 0x82, 0xAC, 0xF0, 0x9F, 0x98, 0x80]).flatten
def twos (k : Nat) : List Nat := (List.replicate k [0xD0, 0xB0]).flatten

example : ([armVB, westmereVB, haswellVB, genericVB false 16, genericVB true 32, iceVB,
    rvvVB (fun _ => 16)].all fun f => f (sample 3) && !f (sample 3 ++ [0xE2]) &&
      !f (sample 3 ++ [0x80])) = true := by decide +kernel
example : ([armVB, westmereVB, haswellVB, genericVB false 16, genericVB true 32, iceVB,
    rvvVB (fun _ => 16)].all fun f => f (sample 20) && !f (sample 20 ++ [0xE2]) &&
      !f (sample 11 ++ [0xC3] ++ sample 9)) = true := by decide +kernel
example : westmereVB (twos 120) = true ∧ westmereVB (twos 100 ++ [0xD0] ++ twos 19) = false := by
  decide +kernel

end SafetyMargins.ValidateUtf8
