import SafetyMargins.CarriedChecker
namespace SafetyMargins.ShortValidate
open SafetyMargins SafetyMargins.Validator SafetyMargins.ValidExact SafetyMargins.ValidatorSound
open SafetyMargins.ReplacementMore (Bytes)
set_option autoImplicit false
set_option linter.unusedSimpArgs false

/-! # 8. icelake: `find_error_block` and `single_pass`

`find_error_block` (src/icelake/icelake_utf8_validation.inl.cpp:215-276) below
`run_validator::min_length = 192`, and the `single_pass` of `run_validator`,
which `RunValidator.iceRun` uses. The steps of `find_error_block` that need
256 bytes (its alignment and its ASCII skip) do not run. -/

/-- `block_checker::valid()`. -/
def okS (s : CS) : Bool := !(s.err || s.inc)

/-- `find_error_short` (:201-213). -/
def iceShortF (bs : List Nat) : Nat → Nat → CS → Bool
  | 0, _, _ => false
  | f + 1, i, s =>
    if i + 64 ≤ bs.length then iceShortF bs f (i + 64) (nxStep iceE s bs i)
    else if i < bs.length then okS (nxStep iceE s bs i)
    else okS s

/-- `find_error_block(input, len) == nullptr` for `len < 256`. A masked load
reads zeros past the end, as `getD` does. -/
def iceBlock (bs : List Nat) : Bool :=
  let n := bs.length
  if n = 0 then true
  else if n < 64 then asc bs 0 64 || okS (nxStep iceE cs0 bs 0)
  else if asc bs 0 64 = true ∧ (n = 64 ∨ (asc bs (n - 64) n = true ∧
      (128 < n → asc bs 64 128 = true) ∧ (192 < n → asc bs 128 192 = true))) then true
  else if n ≤ 128 then
    let s := nxStep iceE cs0 bs 0
    okS (if 64 < n then nxStep iceE s bs 64 else s)
  else iceShortF bs (n + 1) 0 cs0

theorem iceShortF_sound {bs : List Nat} (hb : Bytes bs) : ∀ f i s, PI bs i s →
    iceShortF bs f i s = true → Valid8 bs := by
  intro f
  induction f with
  | zero => intro _ _ _ h; simp [iceShortF] at h
  | succ f ih =>
    intro i s h hr
    unfold iceShortF at hr
    split at hr
    · exact ih _ _ (pi_nx sound_ice swap_ice hb h) hr
    split at hr
    · exact pi_end hb (pi_nx sound_ice swap_ice hb h) (by omega) hr
    · exact pi_end hb h (by omega) hr

theorem iceBlock_sound {bs : List Nat} (hb : Bytes bs) (h256 : bs.length < 256)
    (h : iceBlock bs = true) : Valid8 bs := by
  have s1 := pi_nx sound_ice swap_ice hb (pi_start bs)
  unfold iceBlock at h
  simp only at h
  split at h
  · rename_i h0; rw [List.length_eq_zero_iff.mp h0]; rfl
  split at h
  · simp only [Bool.or_eq_true] at h
    rcases h with h | h
    · exact ascii_valid bs fun i hi => asc_lt h i (by omega) (by omega)
    · exact pi_end hb s1 (by omega) h
  split at h
  · rename_i hc
    obtain ⟨a, b⟩ := hc
    refine ascii_valid bs fun i hi => ?_
    by_cases h1 : i < 64
    · exact asc_lt a i (by omega) h1
    rcases b with b | ⟨b, c, d⟩
    · omega
    by_cases h2 : bs.length - 64 ≤ i
    · exact asc_lt b i h2 hi
    by_cases h3 : i < 128
    · exact asc_lt (c (by omega)) i (by omega) h3
    · exact asc_lt (d (by omega)) i (by omega) (by omega)
  split at h
  · split at h
    · exact pi_end hb (pi_nx sound_ice swap_ice hb s1) (by omega) h
    · exact pi_end hb s1 (by omega) h
  · exact iceShortF_sound hb _ _ _ (pi_start bs) h

/-- `is_cut(end)` (src/generic/utf8_validation/utf8_run_validator.h:78-81), clear, is `lastOk`; the loop
of `single_pass` (:229-237). -/
def singleF (bs : List Nat) : Nat → Nat → CS → Bool
  | 0, _, _ => false
  | f + 1, p, s =>
    if p + 64 ≤ bs.length then singleF bs f (p + 64) (naStep iceE s bs p)
    else !(s.err || (decide (p ≠ bs.length) && reg iceE bs (bs.length - 64) false 0 64)) &&
      lastOk bs bs.length

theorem singleF_sound {bs : List Nat} (hb : Bytes bs) (hn : 67 ≤ bs.length) : ∀ f p s, PI bs p s →
    singleF bs f p s = true → Valid8 bs := by
  intro f
  induction f with
  | zero => intro _ _ _ h; simp [singleF] at h
  | succ f ih =>
    intro p s h hr
    unfold singleF at hr
    split at hr
    · exact ih _ _ (pi_na sound_ice swap_ice hb h) hr
    · simp only [Bool.and_eq_true, Bool.not_eq_true', Bool.or_eq_false_iff] at hr
      obtain ⟨⟨a, b⟩, c⟩ := hr
      refine cover bs hb (upto_ext hb (h a).1 fun i i1 i2 => ?_) (lastOk_whole (by omega) c)
      have : decide (p ≠ bs.length) = true := by simp; omega
      rw [this, Bool.true_and] at b
      exact reg_lp sound_ice hb b (Or.inr (Or.inr ⟨rfl, by omega⟩)) i (by omega) (by omega)

/-- `while (end - p >= block && ascii block) p += block` with blocks of `m`
bytes. -/
def blockSkip (bs : List Nat) (m : Nat) : Nat → Nat → Nat
  | 0, p => p
  | f + 1, p => if p + m ≤ bs.length ∧ asc bs p (p + m) = true then blockSkip bs m f (p + m) else p

theorem blockSkip_spec (bs : List Nat) (m : Nat) : ∀ f p, p ≤ bs.length → p ≤ blockSkip bs m f p ∧
    blockSkip bs m f p ≤ bs.length ∧ (blockSkip bs m f p = p ∨ p + m ≤ blockSkip bs m f p) ∧
    ∀ i, p ≤ i → i < blockSkip bs m f p → bs.getD i 0 < 0x80 := by
  intro f
  induction f with
  | zero => intro p h; exact ⟨Nat.le_refl _, h, Or.inl rfl, fun i a b => by simp [blockSkip] at b; omega⟩
  | succ f ih =>
    intro p h
    unfold blockSkip
    split
    · rename_i hc
      obtain ⟨a, b, -, d⟩ := ih (p + m) (by omega)
      refine ⟨by omega, b, Or.inr a, fun i i1 i2 => ?_⟩
      by_cases hi : i < p + m
      · exact asc_lt hc.2 i i1 hi
      · exact d i (by omega) i2
    · exact ⟨Nat.le_refl _, h, Or.inl rfl, fun i a b => by omega⟩

end SafetyMargins.ShortValidate
