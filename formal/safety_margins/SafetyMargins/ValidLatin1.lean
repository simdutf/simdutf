import SafetyMargins.Exact
import SafetyMargins.Block12
/-
`valid_utf8_to_latin1.h`, the `convert_valid` decoder to Latin-1.

Its contract (`include/simdutf/implementation.h`) requires valid UTF-8 that
Latin-1 can represent: every character is an ASCII byte, or `0xC2`/`0xC3`
followed by one continuation byte (`LV`). Each block is 64 ASCII bytes or a
block of the 1-byte/2-byte kernel (`Block12`); the loop does not reject a
block that starts on a continuation byte. On `LV` input:

* every state is a state of `Utf8.Reach`, the cursor is `L` of the consumed
  bytes, and every block head is a leading byte (`vreach_reach`);
* no two continuation bytes are adjacent (`LV.no2`), so 8 bytes hold at least
  4 leading bytes and every store fits with the header's `K = 4`
  (`valid_latin1_store`); `K = 3` overflows (`valid_latin1_K3_fails`);
* `convert_ascii_tail` and the scalar tail write exactly `L` of the bytes
  they convert (`valid_latin1_ascii_tail`, `valid_latin1_tail`).
-/
namespace SafetyMargins.ValidLatin1
open SafetyMargins SafetyMargins.Utf8 SafetyMargins.Validator SafetyMargins.Exact
  SafetyMargins.Tables SafetyMargins.TableFacts

/-- Valid UTF-8 whose characters Latin-1 can represent. -/
inductive LV : List Nat → Prop
  | nil : LV []
  | one (a : Nat) (rest : List Nat) (ha : a < 0x80) (h : LV rest) : LV (a :: rest)
  | two (c d : Nat) (rest : List Nat) (hc : 0xC2 ≤ c ∧ c ≤ 0xC3)
      (hd : 0x80 ≤ d ∧ d < 0xC0) (h : LV rest) : LV (c :: d :: rest)

theorem LV.lt256 {bs : List Nat} (h : LV bs) : ∀ b ∈ bs, b < 256 := by
  induction h with
  | nil => simp
  | one a rest ha _ ih =>
    intro b hb; simp at hb; rcases hb with rfl | hb
    · omega
    · exact ih b hb
  | two c d rest hc hd _ ih =>
    intro b hb; simp at hb; rcases hb with rfl | rfl | hb
    · omega
    · omega
    · exact ih b hb

/-- The first byte is not a continuation byte. -/
theorem LV.first {bs : List Nat} (h : LV bs) (hne : bs ≠ []) : isCont (bs.getD 0 0) = false := by
  cases h with
  | nil => exact absurd rfl hne
  | one a rest ha _ => simp [isCont]; omega
  | two c d rest hc hd _ => simp [isCont]; omega

/-- A continuation byte follows only `0xC2` or `0xC3`: neither an ASCII byte
nor another continuation byte. -/
theorem LV.next {bs : List Nat} (h : LV bs) :
    ∀ i, i + 1 < bs.length → isCont (bs.getD (i + 1) 0) = true →
      0xC2 ≤ bs.getD i 0 ∧ bs.getD i 0 ≤ 0xC3 := by
  induction h with
  | nil => intro i hi; simp at hi
  | one a rest ha hr ih =>
    intro i hi hc
    cases i with
    | zero =>
      simp at hc ⊢
      cases hr with
      | nil => simp at hi
      | one a' rest' ha' _ => simp [isCont] at hc; omega
      | two c d rest' hc' hd _ => simp [isCont] at hc; omega
    | succ i =>
      simp only [List.getD_cons_succ] at hc ⊢
      exact ih i (by simp at hi; omega) hc
  | two c d rest hc hd hr ih =>
    intro i hi hcont
    cases i with
    | zero => simp; omega
    | succ i =>
      cases i with
      | zero =>
        simp at hcont ⊢
        cases hr with
        | nil => simp at hi
        | one a' rest' ha' _ => simp [isCont] at hcont; omega
        | two c' d' rest' hc' hd' _ => simp [isCont] at hcont; omega
      | succ i =>
        simp only [List.getD_cons_succ] at hcont ⊢
        exact ih i (by simp at hi; omega) hcont

theorem LV.after_ascii {bs : List Nat} (h : LV bs) (i : Nat) (hi : i + 1 < bs.length)
    (ha : bs.getD i 0 < 0x80) : isCont (bs.getD (i + 1) 0) = false := by
  cases hc : isCont (bs.getD (i + 1) 0)
  · rfl
  · have := h.next i hi hc; omega

theorem LV.no2 {bs : List Nat} (h : LV bs) (i : Nat) (hi : i + 1 < bs.length)
    (hc : isCont (bs.getD i 0) = true) : isCont (bs.getD (i + 1) 0) = false := by
  cases hc' : isCont (bs.getD (i + 1) 0)
  · rfl
  · have := h.next i hi hc'
    simp only [isCont, Bool.and_eq_true, decide_eq_true_eq] at hc; omega

/-- The heads `(t, o)` of the loop of `valid_utf8_to_latin1.h`
(src/generic/utf8_to_latin1/valid_utf8_to_latin1.h:34-51) on bytes `bs`: an
ASCII block, or a block of `convert_1_2_byte_utf8_block_to_latin1`, with no
test but the loop test (`hlen`). -/
inductive VReach (bs : List Nat) : Nat → Nat → Prop
  | start : VReach bs 0 0
  | ascii (t o : Nat) (h : VReach bs t o) (hlen : t + 64 ≤ bs.length)
      (hascii : ∀ i, i < 64 → bs.getD (t + i) 0 < 0x80) : VReach bs (t + 64) (o + 64)
  | block (t o c : Nat) (h : VReach bs t o) (hlen : t + 64 ≤ bs.length)
      (hc : Block12.Cons bs t c) : VReach bs (t + c) (o + cnt (((bs.map w01).drop t).take c))

theorem getD_w01_map (bs : List Nat) (i : Nat) (hi : i < bs.length) :
    (bs.map w01).getD i 0 = w01 (bs.getD i 0) := by
  simp [List.getD_eq_getElem?_getD, List.getElem?_map, List.getElem?_eq_getElem hi]

theorem w01_ne_zero (b : Nat) (h : isCont b = false) : w01 b ≠ 0 := by
  simp [w01, h]

theorem LV.noAdj {bs : List Nat} (h : LV bs) {t : Nat} (hlen : t + 64 ≤ bs.length) :
    Block12.NoAdj bs t := fun i hi hc => h.no2 (t + i) (by omega) hc

theorem ascii_w01 {bs : List Nat} {t a : Nat} (ha : t + a ≤ bs.length)
    (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) : ∀ i, i < a → (bs.map w01).getD (t + i) 0 = 1 := by
  intro i hi
  rw [getD_w01_map bs (t + i) (by omega)]
  have := hascii i hi
  have hnc : isCont (bs.getD (t + i) 0) = false := by
    simp only [isCont, Bool.and_eq_false_iff, decide_eq_false_iff_not]; left; omega
  simp only [w01, hnc, Bool.false_eq_true, ↓reduceIte]

/-- On `LV` input, every state of the loop is a state of `Reach`, the cursor
is `L` of the consumed bytes, and every block head is a leading byte or the
end of the input. -/
theorem vreach_reach {bs : List Nat} (hv : LV bs) :
    ∀ t o, VReach bs t o →
      Reach (bs.map w01) false t t o ∧ o = L ((bs.map w01).take t) ∧
      (bs.length ≤ t ∨ isCont (bs.getD t 0) = false) := by
  intro t o h
  induction h with
  | start =>
    refine ⟨Reach.start, by simp, ?_⟩
    by_cases hne : bs = []
    · left; simp [hne]
    · exact Or.inr (hv.first hne)
  | ascii t o h hlen hascii ih =>
    have ha := ascii_w01 hlen hascii
    refine ⟨Reach.ascii t o ih.1 ha, by rw [L_take_add, L_ones _ _ _ ha, ← ih.2.1], ?_⟩
    by_cases hend : bs.length ≤ t + 64
    · exact Or.inl hend
    · exact Or.inr (by simpa using hv.after_ascii (t + 63) (by omega) (hascii 63 (by omega)))
  | block t o c h hlen hc ih =>
    refine ⟨Reach.block t o c ih.1, by rw [L_take_add, ← Block12.w01_exact, ← ih.2.1], ?_⟩
    rcases hc with ⟨rfl, h63⟩ | ⟨rfl, h63⟩
    · by_cases hend : bs.length ≤ t + 64
      · exact Or.inl hend
      · right
        cases hct : isCont (bs.getD (t + 63) 0)
        · simp only [isCont, Bool.and_eq_false_iff, decide_eq_false_iff_not] at hct
          exact hv.after_ascii (t + 63) (by omega) (by omega)
        · exact hv.no2 (t + 63) (by omega) hct
    · exact Or.inr (Block12.lead_ge h63)

/-- `valid_latin1_leading_bytes`
(src/generic/utf8_to_latin1/valid_utf8_to_latin1.h:12). -/
def kVL : Nat := 4

/-- **Stores and loads of a block**: with the header's `K = 4`, the eight
stores end inside `L`, and the loads (up to byte `t + 64`) in the input. -/
theorem valid_latin1_store {bs : List Nat} (hv : LV bs) {t o : Nat} (h : VReach bs t o)
    (hloop : t + 64 + (tk kVL (bs.map w01) + 1) ≤ bs.length) :
    (∀ i, i < 8 → Block12.storeEnd (bs.map w01) t o i ≤ L (bs.map w01)) ∧ t + 65 ≤ bs.length := by
  have hl : t + 64 + (tk kVL (bs.map w01) + 1) ≤ (bs.map w01).length := by simpa using hloop
  refine ⟨fun i hi => Block12.store_fits hl (Nat.le_of_eq (vreach_reach hv t o h).2.1)
    (Block12.budget4 w01_contZero hv.lt256 (by omega) (hv.noAdj (by omega))) hi, ?_⟩
  have := Block12.load_fits (by decide) hl
  simp at this; omega

/-- **`convert_ascii_tail`**
(src/generic/utf8_to_latin1/utf8_to_latin1.h:146-180, called at
src/generic/utf8_to_latin1/valid_utf8_to_latin1.h:52-55): after `a` ASCII
bytes the cursor is still inside `L`, and the last, backward, store of 64
bytes starts inside the buffer and ends at `L`. -/
theorem valid_latin1_ascii_tail {bs : List Nat} (hv : LV bs) {t o a : Nat} (h : VReach bs t o)
    (ha : t + a ≤ bs.length) (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) :
    o + a ≤ L (bs.map w01) ∧
    (64 ≤ bs.length → bs.length - 64 < t + a →
      (∀ i, bs.length - 64 ≤ i → i < bs.length → bs.getD i 0 < 0x80) →
      t + a - (bs.length - 64) ≤ o + a ∧
        o + a - (t + a - (bs.length - 64)) + 64 = L (bs.map w01)) := by
  have ho : o + a = L ((bs.map w01).take (t + a)) := by
    rw [L_take_add, L_ones _ _ _ (ascii_w01 ha hascii), ← (vreach_reach hv t o h).2.1]
  refine ⟨by rw [ho]; exact L_take_le _ _, fun h64 hp1 hl => ?_⟩
  have := tail_last (bs.map w01) (t + a) (o + a) ho (by simpa using h64) (by simpa using hp1)
    (by simpa using ha) (fun i h1 h2 => by
      simp only [List.length_map] at h1 h2
      have := ascii_w01 (bs := bs) (t := i) (a := 1) (by omega) (fun j hj => by
        have : j = 0 := by omega
        subst this; exact hl i h1 h2) 0 (by omega)
      simpa using this)
  simpa using this

/-- The scalar tail converts the rest exactly, one output byte per leading
byte: `L` of the rest after the `a` bytes of the ASCII tail. It ends at `L`. -/
theorem valid_latin1_tail {bs : List Nat} (hv : LV bs) {t o a : Nat} (h : VReach bs t o)
    (ha : t + a ≤ bs.length) (hascii : ∀ i, i < a → bs.getD (t + i) 0 < 0x80) :
    o + a + L ((bs.map w01).drop (t + a)) = L (bs.map w01) := by
  have ho : o + a = L ((bs.map w01).take (t + a)) := by
    rw [L_take_add, L_ones _ _ _ (ascii_w01 ha hascii), ← (vreach_reach hv t o h).2.1]
  rw [ho]; exact (L_take_add_drop _ _).symm

/-- Decide `LV` on a concrete input. -/
macro "lv_decide" : tactic => `(tactic| (
  repeat (first
    | exact LV.nil
    | refine LV.one _ _ (by decide) ?_
    | refine LV.two _ _ _ (by decide) (by decide) ?_)))

/-! ## Inputs on which one less fails -/

/-- 32 ASCII bytes, seven `é` (`C3 A9`), 20 ASCII bytes: 66 bytes. -/
def laRead : List Nat :=
  List.replicate 32 0x41 ++ (List.replicate 7 [0xC3, 0xA9]).flatten ++
    List.replicate 20 0x41

/-- **LoongArch UTF-32, `K = 1`: a call loads past the input.** On `laRead`,
which is valid UTF-8, the loop test admits the block at 0 with `K = 1` and
rejects it with `K = 2`. The calls of src/lsx/lsx_convert_utf8_to_utf32.cpp
and src/lasx/lasx_convert_utf8_to_utf32.cpp are: ASCII at 0 and 16 (mask
`0xFFFF`, 16 bytes), the `0xaaa` path at 32 (12 bytes), and the row of mask
`0xFFE` at 44 (7 bytes; `TableFacts.lv_rows`). They reach byte 51, below
`pos + 52`. The inner loop then calls at 51, and the call begins with a
16-byte load (`__lsx_vld`) of bytes 51 to 66: byte 66 is past the input. The
stores need only `K = 1`; this read is what sets `K = 2`. -/
theorem la_read_K1 :
    let bs := laRead
    let xs := bs.map w01
    bs.length = 66 ∧
      emask xs 0 16 = 0xFFFF ∧ emask xs 16 16 = 0xFFFF ∧
      emask xs 32 12 = 0xAAA ∧ emask xs 44 12 = 0xFFE ∧
      Reach xs true 0 51 44 ∧
      0 + 64 + (tk 1 xs + 1) ≤ xs.length ∧
      ¬ (0 + 64 + (tk 2 xs + 1) ≤ xs.length) ∧
      ¬ (0 + 51 + 15 < bs.length) := by
  intro bs xs
  refine ⟨by decide, by decide, by decide, by decide, by decide, ?_,
    by decide, by decide, by decide⟩
  have h1 : Reach xs true 0 0 0 := Reach.enter 0 0 Reach.start (by decide)
  have h2 : Reach xs true 0 16 16 :=
    Reach.call 0 0 0 16 16 h1 (by decide) (Step.conv 0 0 16 16 (by decide) (by decide) (by decide))
  have h3 : Reach xs true 0 32 32 :=
    Reach.call 0 16 16 32 32 h2 (by decide) (Step.conv 16 16 16 16 (by decide) (by decide) (by decide))
  have h4 : Reach xs true 0 44 38 :=
    Reach.call 0 32 32 44 38 h3 (by decide) (Step.conv 32 32 12 6 (by decide) (by decide) (by decide))
  exact Reach.call 0 44 38 51 44 h4 (by decide) (Step.conv 44 38 7 6 (by decide) (by decide) (by decide))

/-- 24 ASCII bytes, seven `é`, 5 ASCII, two `é`, 16 ASCII, `é`, 2 ASCII:
67 bytes of valid UTF-8, used by `ValidDynamic` and `ValidHybrid`. -/
def lvTight : List Nat :=
  List.replicate 24 0x41 ++ (List.replicate 7 [0xC3, 0xA9]).flatten ++
    List.replicate 5 0x41 ++ (List.replicate 2 [0xC3, 0xA9]).flatten ++
    List.replicate 16 0x41 ++ [0xC3, 0xA9, 0x41, 0x41]

/-- **`K = 3` overflows on input the contract allows**: `Block12.valid68`,
the block at 0 (`Block12.valid_K3_fails`). -/
theorem valid_latin1_K3_fails :
    let xs := Block12.valid68.map w01
    LV Block12.valid68 ∧ VReach Block12.valid68 0 0 ∧
      0 + 64 + (tk 3 xs + 1) ≤ xs.length ∧ ¬ (0 + 64 + (tk kVL xs + 1) ≤ xs.length) ∧
      Block12.storeEnd xs 0 0 7 = L xs + 1 := by
  refine ⟨?_, VReach.start, Block12.valid_K3_fails.2.2⟩
  unfold Block12.valid68
  simp only [List.replicate, List.flatten, List.cons_append]
  lv_decide

end SafetyMargins.ValidLatin1
