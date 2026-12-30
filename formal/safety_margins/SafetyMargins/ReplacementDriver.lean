import SafetyMargins.SawError
/-
UTF-8 → UTF-16 with replacement: the driver of
src/utf8_to_utf16_with_replacement.inl.h (parts (b) and (d) of
`ReplacementRest`, whose header describes them).
-/
namespace SafetyMargins.ReplacementRest
open SafetyMargins SafetyMargins.Replacement SafetyMargins.ReplacementMore
open SafetyMargins.Utf8 (w16)
set_option autoImplicit false
set_option linter.unusedSimpArgs false

/-! # (b), (d) UTF-8 → UTF-16: the window boundary and the driver

Line numbers without a file are in src/utf8_to_utf16_with_replacement.inl.h. -/

/-- `utf8_boundary_before` (src/utf8_to_utf16_with_replacement.inl.h:52-67) as
written: the early return, then the `for` with `(b & 0xC0) != 0x80` and the
condition `i > 0 && i + 3 > limit`. -/
def boundaryFor (bs : List Nat) (limit : Nat) : Nat → Nat → Nat
  | 0, _ => limit
  | f + 1, i =>
    if 0 < i ∧ limit < i + 3 then
      (if !(bs.getD (i - 1) 0 &&& 0xC0 == 0x80) then i - 1 else boundaryFor bs limit f (i - 1))
    else limit

def boundaryCpp (bs : List Nat) (limit : Nat) : Nat :=
  if !(bs.getD limit 0 &&& 0xC0 == 0x80) then limit else boundaryFor bs limit (limit + 1) limit

theorem getD_byte (bs : List Nat) (hb : Bytes bs) (j : Nat) : bs.getD j 0 < 256 := by
  rw [List.getD_eq_getElem?_getD]
  cases e : bs[j]? with
  | none => simp
  | some v => simpa using hb v (List.mem_of_getElem? e)

theorem boundaryCpp_eq (bs : List Nat) (hb : Bytes bs) (limit : Nat) :
    boundaryCpp bs limit = boundaryBefore bs limit := by
  have hc : ∀ j, (bs.getD j 0 &&& 0xC0 == 0x80) = isCont (bs.getD j 0) := by
    intro j
    rw [(masks _ (getD_byte bs hb j)).1]; unfold isCont; exact decide_eq_decide.mpr (by omega)
  have step : ∀ f i, 0 < i → limit < i + 3 → boundaryFor bs limit (f + 1) i =
      if isCont (bs.getD (i - 1) 0) then boundaryFor bs limit f (i - 1) else i - 1 := by
    intro f i h1 h2
    simp only [boundaryFor, hc, h1, h2, and_self, ↓reduceIte]
    cases isCont (bs.getD (i - 1) 0) <;> rfl
  have stop : ∀ f i, ¬ (0 < i ∧ limit < i + 3) → boundaryFor bs limit f i = limit := by
    intro f i h; cases f
    · rfl
    · simp only [boundaryFor, h, ↓reduceIte]
  unfold boundaryCpp boundaryBefore
  rw [hc]
  cases h : isCont (bs.getD limit 0)
  · rfl
  simp only [Bool.not_true, Bool.false_eq_true, ↓reduceIte]
  rcases limit with _ | _ | _ | l
  · rfl
  · rw [step _ _ (by omega) (by omega)]; simp only [boundaryScan, Nat.add_sub_cancel]
    rw [stop _ _ (by omega)]
  · rw [step _ _ (by omega) (by omega)]; simp only [boundaryScan, Nat.add_sub_cancel]
    rw [step _ _ (by omega) (by omega)]; simp only [Nat.add_sub_cancel]
    rw [stop _ _ (by omega)]
  · rw [step _ _ (by omega) (by omega)]; simp only [boundaryScan, Nat.add_sub_cancel]
    rw [step _ _ (by omega) (by omega)]; simp only [Nat.add_sub_cancel]
    rw [step _ _ (by omega) (by omega)]; simp only [Nat.add_sub_cancel]
    rw [stop _ _ (by omega)]

theorem ite_le' {p : Prop} [Decidable p] {a b x : Nat} :
    ((if p then a else b) ≤ x) ↔ ((p → a ≤ x) ∧ (¬p → b ≤ x)) := by
  split <;> simp_all
theorem le_ite' {p : Prop} [Decidable p] {a b x : Nat} :
    (x ≤ (if p then a else b)) ↔ ((p → x ≤ a) ∧ (¬p → x ≤ b)) := by
  split <;> simp_all

theorem dchar_cont (zs : List Nat) (k u : Nat) (h : dchar zs = some (k, u)) :
    ∀ j, 1 ≤ j → j < k → isCont (zs.getD j 0) = true := by
  rcases zs with _ | ⟨b, _ | ⟨b1, _ | ⟨b2, _ | ⟨b3, r⟩⟩⟩⟩ <;> simp only [dchar] at h <;>
    repeat' (first | (simp only [reduceCtorEq] at h) | split at h)
  all_goals
    simp only [Option.some.injEq, Prod.mk.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
  all_goals
    intro j hj1 hj2
    try simp only [ite_le', le_ite'] at *
    rcases j with _ | _ | _ | _ | j <;>
      simp only [List.getD_cons_succ, List.getD_cons_zero, isCont, decide_eq_true_eq] <;> omega

theorem dchar_prefix (zs : List Nat) (k u m : Nat) (h : dchar zs = some (k, u)) (hm : k ≤ m) :
    dchar (zs.take m) = some (k, u) := by
  rcases zs with _ | ⟨b, _ | ⟨b1, _ | ⟨b2, _ | ⟨b3, r⟩⟩⟩⟩ <;> simp only [dchar] at h <;>
    repeat' (first | (simp only [reduceCtorEq] at h) | split at h)
  all_goals
    simp only [Option.some.injEq, Prod.mk.injEq] at h
    obtain ⟨rfl, rfl⟩ := h
  all_goals
    obtain ⟨t, rfl⟩ := Nat.exists_eq_add_of_le hm
    rw [Nat.add_comm]
    simp only [List.take_succ_cons, dchar]
    repeat' (first | rfl | omega | (split <;> try omega))

/-- If `dchar` accepts at the head of `zs`, it accepts the same character on
`zs.take m` when byte `m ≥ 1` is not a continuation byte (or `m` is past the
end). -/
theorem dchar_take (zs : List Nat) (m k u : Nat) (h : dchar zs = some (k, u)) (hm : 1 ≤ m)
    (hc : m < zs.length → isCont (zs.getD m 0) = false) : dchar (zs.take m) = some (k, u) := by
  by_cases hkm : k ≤ m
  · exact dchar_prefix zs k u m h hkm
  · have hlen := (dchar_run zs k u h).2.2
    have := dchar_cont zs k u h m hm (by omega)
    rw [hc (by omega)] at this; cases this

theorem dchar_le4 (zs : List Nat) (k u : Nat) (h : dchar zs = some (k, u)) : k ≤ 4 := by
  rcases zs with _ | ⟨b, _ | ⟨b1, _ | ⟨b2, _ | ⟨b3, r⟩⟩⟩⟩ <;> simp only [dchar] at h <;>
    repeat' (first | (simp only [reduceCtorEq] at h) | split at h)
  all_goals
    simp only [Option.some.injEq, Prod.mk.injEq] at h
    omega

/-- **The window ends on a boundary, so its errors are errors of the input.**
`ys` is the rest of the input, `w` the window: either `w` is the end of `ys`
or no character straddles byte `w` (`Replacement.Boundary`). Then `dchar` failing at `e < w` in the
window fails at `e` in `ys`: no sequence is cut by the window's end. -/
theorem window_error (ys : List Nat) (w e : Nat) (hw : w ≤ ys.length)
    (hb : w < ys.length → Boundary ys w) (he : e < w)
    (hd : dchar ((ys.take w).drop e) = none) : dchar (ys.drop e) = none := by
  cases h : dchar (ys.drop e) with
  | none => rfl
  | some ku =>
    obtain ⟨k, u⟩ := ku
    have hlen := (dchar_run _ k u h).2.2
    by_cases hcut : w < e + k ∧ w < ys.length ∧ isCont (ys.getD w 0) = true
    · -- four continuation bytes end at `w`: `e` is one of them
      exfalso
      obtain ⟨h1, h2, h3⟩ := hcut
      have hk4 := dchar_le4 _ k u h
      rcases hb h2 with h4 | h4
      · rw [h4] at h3; cases h3
      · have h5 := h4 (w - e) (by omega) (by omega)
        rw [show w - (w - e) = e by omega] at h5
        have hx : ys.drop e = ys.getD e 0 :: ys.drop (e + 1) := by
          rw [List.drop_eq_getElem_cons (by omega : e < ys.length), List.getD_eq_getElem?_getD,
            List.getElem?_eq_getElem (by omega : e < ys.length)]; rfl
        rw [hx, (cont_head _ _ h5).1] at h; cases h
    by_cases hkw : e + k ≤ w
    · have := dchar_prefix (ys.drop e) k u (w - e) h (by omega)
      rw [← List.drop_take, hd] at this; cases this
    have := dchar_take (ys.drop e) (w - e) k u h (by omega) (by
      intro hl
      have : (ys.drop e).getD (w - e) 0 = ys.getD w 0 := by
        simp only [List.getD_eq_getElem?_getD, List.getElem?_drop]
        rw [show e + (w - e) = w by omega]
      rw [this]
      simp at hl
      cases hx : isCont (ys.getD w 0)
      · rfl
      · exact absurd ⟨by omega, by omega, hx⟩ hcut)
    rw [← List.drop_take] at this
    rw [this] at hd; cases hd

/-- The bulk window of the driver (:147-149): no character of the rest of the input straddles its end. -/
theorem bulk_window (ys : List Nat) (l : Nat) (hl : l < ys.length) :
    boundaryBefore ys l ≤ ys.length ∧
    (boundaryBefore ys l < ys.length → Boundary ys (boundaryBefore ys l)) := by
  obtain ⟨h1, h2⟩ := boundary_spec ys l
  exact ⟨by omega, fun _ => h2⟩

/-! ## The driver `transcode_utf8_to_utf16_with_replacement<endian>` -/

/-- What the driver reads from the bulk `_with_errors` call (:150-151): `ok`
(`error == SUCCESS`), `verr` (`is_utf8_validation_error`), `cnt` (`count`),
and `se`, the end of its stores relative to its output pointer. -/
structure BRes where
  ok : Bool
  verr : Bool
  cnt : Nat
  se : Nat

/-- The contract of the bulk call, on its window `win` (assumed: it is what
`Replacement.lean` part (i) and `ReplacementMore` B2 read from the kernels).
Success: the window is valid and `count` is its UTF-16 length. A validation
error at `count < window`: the bytes before it are valid and `dchar` fails
there, in the window. Stores: at most 5 units past the output of a valid
prefix (`Replacement.gap_all`, `Block12.overshoot`). -/
def BSpec (K : List Nat → BRes) : Prop :=
  ∀ win : List Nat, Bytes win → win ≠ [] →
    ((K win).ok = true → ValidExact.Valid8 win ∧ (K win).cnt = L (win.map w16)) ∧
    ((K win).ok = false → (K win).verr = true → (K win).cnt < win.length →
      ValidExact.Valid8 (win.take (K win).cnt) ∧ dchar (win.drop (K win).cnt) = none) ∧
    (∃ c, c ≤ win.length ∧ ValidExact.Valid8 (win.take c) ∧
      (K win).se ≤ L ((win.take c).map w16) + 5)

/-- `convert_valid_prefix` (:29-36) returns `(units, end of stores)`: on valid
input, exact (`ValidExact.lean`). -/
def CVSpec (CV : List Nat → Nat × Nat) : Prop :=
  ∀ v, ValidExact.Valid8 v → (CV v).1 = L (v.map w16) ∧ (CV v).2 ≤ L (v.map w16)

/-- `utf16_length_from_utf8` on valid input (:165). -/
def ULSpec (UL : List Nat → Nat) : Prop :=
  ∀ v, ValidExact.Valid8 v → UL v = L (v.map w16)

/-- `VSpec`, and `input_count` is the whole input on success (on an
error the driver converts `input_count` bytes, :180-184). -/
def VSpec2 (V : List Nat → VRes) : Prop :=
  VSpec V ∧ ∀ ys, Bytes ys → ys ≠ [] → (V ys).ok = true → (V ys).p = ys.length

theorem vwcF_len : ∀ f (ys : List Nat), Bytes ys → ys.length ≤ f → (vwcF f ys).1 = true →
    (vwcF f ys).2.1 = ys.length := by
  intro f
  induction f with
  | zero => intro ys _ hl _; simp [vwcF]; omega
  | succ f ih =>
    intro ys hb hl h
    rcases ys with _ | ⟨b, r⟩
    · rfl
    have hv : vchar (b :: r) = dchar (b :: r) := vchar_eq_dchar _ hb
    cases hd : dchar (b :: r) with
    | none =>
      have e : vwcF (f + 1) (b :: r) = (false, 0, 0) := by simp only [vwcF, hv, hd]
      rw [e] at h; cases h
    | some ku =>
      obtain ⟨k, u⟩ := ku
      obtain ⟨-, hk1, hk2⟩ := dchar_run _ k u hd
      have e : vwcF (f + 1) (b :: r) = ((vwcF f ((b :: r).drop k)).1,
          k + (vwcF f ((b :: r).drop k)).2.1, u + (vwcF f ((b :: r).drop k)).2.2) := by
        simp only [vwcF, hv, hd]
      rw [e] at h ⊢
      have := ih ((b :: r).drop k) (bytes_drop hb k) (by simp at hl ⊢; omega) h
      simp only at this ⊢
      rw [this, List.length_drop]; omega

theorem scalarV_spec2 : VSpec2 scalarV :=
  ⟨scalarV_spec, fun ys hb _ h => vwcF_len ys.length ys hb (Nat.le_refl _) h⟩

/-- `validate_utf8` (:168), called on fewer than `min_bulk = 256` bytes: it
accepts only valid UTF-8. The driver needs nothing else from it: on `false`,
`validate_utf8_with_counts` decides. -/
def VBSpec (VB : List Nat → Bool) : Prop :=
  ∀ ys, Bytes ys → ys ≠ [] → ys.length < 256 → VB ys = true → ValidExact.Valid8 ys

section
variable (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
  (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (xs : List Nat)

/-- **`transcode_utf8_to_utf16_with_replacement<endian>`** (:125-196) on `xs`,
with fuel: `some (written, hi)` where `hi` bounds the end of every store
(`none`: fuel exhausted). `d` is the `error_density`. The scalar
`convert_with_replacement` (:135, :160, :177) writes `count` of its input one
unit at a time (`Replacement.count`). After an error,
`replace_stray_continuations` (:110-123) writes one U+FFFD per continuation
byte. -/
def tr : Nat → Nat → Nat → Nat × Nat → Nat → Option (Nat × Nat)
  | 0, _, _, _, _ => none
  | f + 1, pos, written, d, hi =>
    if pos < xs.length then
      let ys := xs.drop pos
      if 2 ≤ d.1 then
        let s := stretchLen ys d.2
        tr f (pos + s) (written + count (ys.take s)) (nextDens d)
          (max hi (written + count (ys.take s)))
      else
      let rem := xs.length - pos
      if 256 ≤ rem then
        let win := boundaryBefore ys (rem - 32)
        let r := K (ys.take win)
        let hi1 := max hi (written + r.se)
        if r.ok then tr f (pos + win) (written + r.cnt) (0, 1024) hi1
        else if r.verr = true ∧ r.cnt < win then
          let units := if r.cnt ≠ 0 then UL (ys.take r.cnt) else 0
          let q := pos + r.cnt + msub (xs.drop (pos + r.cnt))
          let s := stray (xs.drop q)
          tr f (q + s) (written + units + 1 + s) (addPrefix d r.cnt units)
            (max hi1 (written + units + 1 + s))
        else some (written + count ys, max hi1 (written + count ys))
      else if VB ys then some (written + (CV ys).1, max hi (written + (CV ys).2))
      else
        let v := V ys
        if v.ok = true ∨ v.verr = false ∨ rem ≤ v.p then
          some (written + count ys, max hi (written + count ys))
        else
          let units := if v.p ≠ 0 then (CV (ys.take v.p)).1 else 0
          let hi1 := if v.p ≠ 0 then max hi (written + (CV (ys.take v.p)).2) else hi
          let q := pos + v.p + msub (xs.drop (pos + v.p))
          let s := stray (xs.drop q)
          tr f (q + s) (written + units + 1 + s) (addPrefix d v.p units)
            (max hi1 (written + units + 1 + s))
    else some (written, hi)
end

theorem count_of_valid8 (v : List Nat) (h : ValidExact.Valid8 v) : count v = L (v.map w16) := by
  have := count_valid_append v [] _ (validRun_of_valid8 v h)
  rw [List.append_nil] at this; rw [this]; rfl

theorem take_ne_nil (ys : List Nat) (n : Nat) (h1 : 1 ≤ n) (h2 : 1 ≤ ys.length) : ys.take n ≠ [] := by
  intro h; have := congrArg List.length h
  simp only [List.length_take, List.length_nil] at this; omega

/-- **The driver's stores.** From any reachable state, every store of the rest
of the run (bulk calls, U+FFFD, `convert_valid_prefix`, the scalar decoder)
ends inside `count xs`, and the result is `count xs`, whatever the
`short_prefixes` counter and for every `stretch` of at least 4: they only pick
between paths. -/
theorem tr_safe (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
    (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (hK : BSpec K) (hV : VSpec2 V) (hVB : VBSpec VB)
    (hCV : CVSpec CV) (hUL : ULSpec UL)
    (xs : List Nat) (hb : Bytes xs) :
    ∀ f pos written d hi w' hi', RReach xs pos written → 4 ≤ d.2 → hi ≤ count xs →
      tr K V VB CV UL xs f pos written d hi = some (w', hi') → w' = count xs ∧ hi' ≤ count xs := by
  intro f
  induction f with
  | zero => intro _ _ _ _ _ _ _ _ _ h; simp [tr] at h
  | succ f ih =>
    intro pos written d hi w' hi' h hst hhi hres
    have hinv := rreach_inv xs pos written h
    unfold tr at hres
    simp only at hres
    by_cases hp' : xs.length ≤ pos
    · -- pos ≥ length
      rw [ite_eq_right (by omega)] at hres
      simp only [Option.some.injEq, Prod.mk.injEq] at hres
      obtain ⟨rfl, rfl⟩ := hres
      rw [List.drop_eq_nil_of_le (by omega), count_nil] at hinv
      omega
    have hp : pos < xs.length := by omega
    rw [ite_eq_left hp] at hres
    have hne : xs.drop pos ≠ [] := by
      intro h; have := congrArg List.length h; simp at this; omega
    have hbys : Bytes (xs.drop pos) := bytes_drop hb pos
    split at hres
    · -- a stretch for the scalar decoder
      obtain ⟨-, -, t3⟩ := stretch_spec (xs.drop pos) d.2 hst hne
      rw [List.drop_drop] at t3
      have h' := RReach.stretch pos written _ h t3
      have hi2 := rreach_inv xs _ _ h'
      exact ih _ _ _ _ _ _ h' (nextDens_ge d hst) (by omega) hres
    split at hres
    · -- the bulk call
      rename_i _ hbulk
      have hr : 32 + 64 < xs.length - pos := by omega
      have h64 : 64 ≤ boundaryBefore (xs.drop pos) (xs.length - pos - 32) := by
        have := boundary_ge (xs.drop pos) (xs.length - pos - 32); omega
      generalize hw : boundaryBefore (xs.drop pos) (xs.length - pos - 32) = win at *
      have hheld := held_back xs pos hr
      rw [hw] at hheld
      have hwl : (xs.drop pos).take win ≠ [] := take_ne_nil _ win (by omega) (by simp; omega)
      obtain ⟨s1, s2, ⟨c, hc, hv8, hse⟩⟩ :=
        hK ((xs.drop pos).take win) (bytes_take hbys win) hwl
      have hlenw : ((xs.drop pos).take win).length = win := by simp; omega
      rw [hlenw] at hc
      rw [List.take_take, Nat.min_eq_left hc] at hv8 hse
      have hstore := bulk_store xs pos written win c _ _ h hheld hc
        (validRun_of_valid8 _ hv8) hse
      split at hres
      · rename_i hok
        obtain ⟨hv, hcnt⟩ := s1 hok
        have h' := rreach_valid8 h hv
        rw [← hcnt] at h'
        exact ih _ _ _ _ _ _ h' (by decide) (by omega) hres
      · split at hres
        · rename_i hok hv
          obtain ⟨hverr, hlt⟩ := hv
          have hok' : (K ((xs.drop pos).take win)).ok = false := by simpa using hok
          rw [hlenw] at s2
          obtain ⟨hv8', hd⟩ := s2 hok' hverr hlt
          generalize (K ((xs.drop pos).take win)).cnt = vb at *
          rw [List.take_take, Nat.min_eq_left (by omega)] at hv8'
          obtain ⟨bw1, bw2⟩ := bulk_window (xs.drop pos) (xs.length - pos - 32)
            (by simp; omega)
          rw [hw] at bw1 bw2
          have hd' := window_error (xs.drop pos) win vb bw1 bw2 hlt hd
          rw [List.drop_drop] at hd'
          have h' := rreach_stray hb _ _ _ rfl (rreach_error8 hb h hv8' (by omega) hd')
          have hul : (if vb ≠ 0 then UL ((xs.drop pos).take vb) else 0) =
              L (((xs.drop pos).take vb).map w16) := by
            split
            · exact hUL _ hv8'
            · rename_i hz; simp only [Classical.not_not] at hz; subst hz; rfl
          rw [hul] at hres
          have hi2 := rreach_inv xs _ _ h'
          exact ih _ _ _ _ _ _ h' (addPrefix_ge d _ _ hst) (by omega) hres
        · simp only [Option.some.injEq, Prod.mk.injEq] at hres
          obtain ⟨rfl, rfl⟩ := hres; omega
    · -- the validating path
      rename_i hsmall
      obtain ⟨s1, s2⟩ := hV.1 (xs.drop pos) hbys hne
      split at hres
      · rename_i hvb
        have hv := hVB _ hbys hne (by simp; omega) hvb
        have hc := count_of_valid8 _ hv
        simp only [Option.some.injEq, Prod.mk.injEq] at hres
        obtain ⟨rfl, rfl⟩ := hres
        rw [(hCV _ hv).1]
        have := (hCV _ hv).2
        omega
      split at hres
      · simp only [Option.some.injEq, Prod.mk.injEq] at hres
        obtain ⟨rfl, rfl⟩ := hres; omega
      · rename_i hnf
        have hok' : (V (xs.drop pos)).ok = false := by
          cases e : (V (xs.drop pos)).ok
          · rfl
          · exact absurd (Or.inl e) hnf
        have hverr : (V (xs.drop pos)).verr = true := by
          cases e : (V (xs.drop pos)).verr
          · exact absurd (Or.inr (Or.inl e)) hnf
          · rfl
        have hlt : (V (xs.drop pos)).p < (xs.drop pos).length := by
          have : ¬ (xs.length - pos ≤ (V (xs.drop pos)).p) := fun hh => hnf (Or.inr (Or.inr hh))
          simp; omega
        obtain ⟨hv8, hu, hd⟩ := s2 hok' hverr hlt
        rw [List.drop_drop] at hd
        generalize (V (xs.drop pos)).p = p at *
        have hunits : (if p ≠ 0 then (CV ((xs.drop pos).take p)).1 else 0) =
            L (((xs.drop pos).take p).map w16) := by
          split
          · exact (hCV _ hv8).1
          · rename_i hz; simp only [ne_eq, Classical.not_not] at hz; subst hz; rfl
        have hhi1 : (if p ≠ 0 then max hi (written + (CV ((xs.drop pos).take p)).2) else hi) ≤
            max hi (written + L (((xs.drop pos).take p).map w16)) := by
          split
          · have := (hCV _ hv8).2; omega
          · omega
        rw [hunits] at hres
        have h' := rreach_stray hb _ _ _ rfl (rreach_error8 hb h hv8 (by simp at hlt; omega) hd)
        have hi2 := rreach_inv xs _ _ h'
        refine ih _ _ _ _ _ _ h' (addPrefix_ge d _ _ hst) ?_ hres
        omega

theorem msub_pos (ys : List Nat) : 1 ≤ msub ys := by
  unfold msub
  cases ys with
  | nil => exact Nat.le_refl _
  | cons b r =>
    simp only
    repeat' split
    all_goals first | omega | (unfold msubTail; split <;> (try split) <;> omega)

/-- Every iteration advances `pos` (a window of at least 221 bytes, a
`maximal_subpart` of at least one byte, or a stretch of at least one), so `length + 1` steps of fuel
always suffice: the driver terminates. -/
theorem tr_some (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
    (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (xs : List Nat) :
    ∀ f pos written (d : Nat × Nat) hi, 4 ≤ d.2 → xs.length - pos < f →
      (tr K V VB CV UL xs f pos written d hi).isSome := by
  intro f
  induction f with
  | zero => intro _ _ _ _ _ h; omega
  | succ f ih =>
    intro pos written d hi hst hf
    have hw := boundary_ge (xs.drop pos) (xs.length - pos - 32)
    unfold tr
    simp only
    repeat' split
    all_goals first
      | rfl
      | (apply ih _ _ _ _ (addPrefix_ge d _ _ hst); have := msub_pos (xs.drop (pos + (K
          ((xs.drop pos).take (boundaryBefore (xs.drop pos) (xs.length - pos - 32)))).cnt)); omega)
      | (apply ih _ _ _ _ (addPrefix_ge d _ _ hst)
         have := msub_pos (xs.drop (pos + (V (xs.drop pos)).p)); omega)
      | (apply ih _ _ _ _ (by decide); omega)
      | (apply ih _ _ _ _ (nextDens_ge d hst)
         have := (stretch_spec (xs.drop pos) d.2 hst (by
           intro h; have := congrArg List.length h; simp at this; omega)).1
         omega)

section
variable (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
  (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (xs : List Nat)

/-- `transcode_utf8_to_utf16_with_replacement<endian>` on a whole input,
with enough fuel (`tr_some`). -/
def trRun (ys : List Nat) : Option (Nat × Nat) := tr K V VB CV UL ys (ys.length + 1) 0 0 (0, 1024) 0

/-- The recording loop of `locate_utf8_errors` (:254-311), entered with the
validation of the whole input: every error offset in order, the position of
each U+FFFD of a run of continuation bytes included, and whether `more_errors`
was set for another reason than a 17th offset: it gave up on a non-validation
error or an `input_count` past the rest (:274-283), or the scalar
`count_with_replacement` saw an error in a stretch (:255-266,
`ReplacementMore.saw`). `d` is the `error_density` and `n` the number of errors
seen. The C++ keeps the first `max_errors = 16` offsets
(include/simdutf/error.h:162). -/
def locF : Nat → Nat → Nat × Nat → Nat → List Nat × Bool
  | 0, _, _, _ => ([], false)
  | f + 1, pos, d, n =>
    if xs.drop pos = [] then ([], false)
    else if 2 ≤ d.1 ∧ 16 ≤ n then
      let s := stretchLen (xs.drop pos) d.2
      let rest := locF f (pos + s) (nextDens d) n
      (rest.1, saw init ((xs.drop pos).take s) || rest.2)
    else if (V (xs.drop pos)).ok then ([], false)
    else if (V (xs.drop pos)).verr = false ∨ (xs.drop pos).length ≤ (V (xs.drop pos)).p then
      ([], true)
    else
      let err := pos + (V (xs.drop pos)).p
      let q := err + msub (xs.drop err)
      let s := stray (xs.drop q)
      let rest := locF f (q + s) (addPrefix d (V (xs.drop pos)).p (V (xs.drop pos)).u) (n + 1 + s)
      (err :: (List.range' q s ++ rest.1), rest.2)

/-- **`convert_using_locations`** (src/utf8_to_utf16_with_replacement.inl.h:202-245), from the loop over the recorded
offsets on: the guard `err < pos || err >= length` (:219-222) hands the rest
to `transcode`; the gap before `err` goes to `convert_valid_prefix`
(:223-226); one U+FFFD (:227-228); skip the `maximal_subpart` (:229-231).
After the offsets: the guard `pos > length` (:233-235); without
`more_errors`, the last gap (:236-242); with it, `transcode` on the rest
(:243-244). Returns `(returned count, end of stores)`. -/
def cul : List Nat → Bool → Nat → Nat → Nat → Nat × Nat
  | [], more, pos, written, hi =>
    if xs.length < pos then (written, hi)
    else if more = false then
      if pos < xs.length then
        (written + (CV (xs.drop pos)).1, max hi (written + (CV (xs.drop pos)).2))
      else (written, hi)
    else match trRun K V VB CV UL (xs.drop pos) with
      | some (w, h) => (written + w, max hi (written + h))
      | none => (written, hi)
  | err :: es, more, pos, written, hi =>
    if err < pos ∨ xs.length ≤ err then
      match trRun K V VB CV UL (xs.drop pos) with
      | some (w, h) => (written + w, max hi (written + h))
      | none => (written, hi)
    else
      let w1 := if pos < err then written + (CV ((xs.drop pos).take (err - pos))).1 else written
      let hi1 := if pos < err then max hi (written + (CV ((xs.drop pos).take (err - pos))).2)
        else hi
      cul es more (err + msub (xs.drop err)) (w1 + 1) (max hi1 (w1 + 1))

/-- `convert_utf8_to_utf16{le,be,}_with_replacement(input, length, out)`
(src/utf8_to_utf16_with_replacement.inl.h:328-370): the locations of `utf16_length_from_utf8_with_replacement`, capped
at 16 offsets, then `convert_using_locations`: with no error it is one
`convert_valid_prefix` (:206-208). The cap of :211-214 does not fire
(`error_count ≤ 16`). -/
def convertRepl : Nat × Nat :=
  let l := locF V xs (xs.length + 1) 0 (0, 1024) 0
  if l.1 = [] ∧ l.2 = false then CV xs
  else cul K V VB CV UL xs (l.1.take 16) (l.2 || decide (16 < l.1.length)) 0 0 0
end

theorem trRun_safe (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
    (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (hK : BSpec K) (hV : VSpec2 V) (hVB : VBSpec VB)
    (hCV : CVSpec CV) (hUL : ULSpec UL)
    (ys : List Nat) (hb : Bytes ys) :
    ∃ w h, trRun K V VB CV UL ys = some (w, h) ∧ w = count ys ∧ h ≤ count ys := by
  have hs := tr_some K V VB CV UL ys (ys.length + 1) 0 0 (0, 1024) 0 (by decide) (by omega)
  unfold trRun
  cases e : tr K V VB CV UL ys (ys.length + 1) 0 0 (0, 1024) 0 with
  | none => rw [e] at hs; cases hs
  | some r =>
    obtain ⟨w, h⟩ := r
    obtain ⟨h1, h2⟩ := tr_safe K V VB CV UL hK hV hVB hCV hUL ys hb _ 0 0 (0, 1024) 0 w h RReach.start
      (by decide) (Nat.zero_le _) e
    exact ⟨w, h, rfl, h1, h2⟩

theorem cul_rest (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
    (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (hK : BSpec K) (hV : VSpec2 V) (hVB : VBSpec VB)
    (hCV : CVSpec CV) (hUL : ULSpec UL)
    (xs : List Nat) (hb : Bytes xs) (pos written hi : Nat) (hinv : written + count (xs.drop pos) = count xs)
    (hhi : hi ≤ count xs) :
    (match trRun K V VB CV UL (xs.drop pos) with
      | some (w, h) => (written + w, max hi (written + h))
      | none => (written, hi)).1 = count xs ∧
    (match trRun K V VB CV UL (xs.drop pos) with
      | some (w, h) => (written + w, max hi (written + h))
      | none => (written, hi)).2 ≤ count xs := by
  obtain ⟨w, h, e, h1, h2⟩ := trRun_safe K V VB CV UL hK hV hVB hCV hUL (xs.drop pos) (bytes_drop hb pos)
  rw [e]
  exact ⟨by simp only; rw [h1, hinv], by simp only; omega⟩

/-- The offsets of a run of continuation bytes in `convert_using_locations`:
one U+FFFD each, no gap, `maximal_subpart` 1. `R`, `m`: what was recorded after
the run; at most `n - s` offsets of it are left to take. -/
theorem cul_stray (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
    (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (hK : BSpec K) (hV : VSpec2 V) (hVB : VBSpec VB)
    (hCV : CVSpec CV) (hUL : ULSpec UL)
    (xs : List Nat) (hb : Bytes xs) (R : List Nat) (m : Bool) :
    ∀ (zs : List Nat) s n pos written hi, s = stray zs → zs = xs.drop pos → RReach xs pos written →
      pos ≤ xs.length → hi ≤ count xs →
      (∀ n' hi, n' ≤ n - s → RReach xs (pos + s) (written + s) → hi ≤ count xs →
        (cul K V VB CV UL xs (R.take n') (m || decide (n' < R.length)) (pos + s) (written + s) hi).1 =
          count xs ∧
        (cul K V VB CV UL xs (R.take n') (m || decide (n' < R.length)) (pos + s) (written + s) hi).2 ≤
          count xs) →
      (cul K V VB CV UL xs ((List.range' pos s ++ R).take n) (m || decide (n < s + R.length))
        pos written hi).1 = count xs ∧
      (cul K V VB CV UL xs ((List.range' pos s ++ R).take n) (m || decide (n < s + R.length))
        pos written hi).2 ≤ count xs := by
  intro zs
  induction zs with
  | nil =>
    intro s n pos written hi hs _ h _ hhi hR
    subst hs
    simpa [stray] using hR n hi (Nat.le_refl _) h hhi
  | cons b r ih =>
    intro s n pos written hi hs hz h hpos hhi hR
    cases hc : isCont b
    · simp only [stray, hc, Bool.false_eq_true, ↓reduceIte] at hs
      subst hs
      simpa using hR n hi (Nat.le_refl _) h hhi
    simp only [stray, hc, ↓reduceIte, Nat.add_comm 1] at hs
    subst hs
    have hinv := rreach_inv xs pos written h
    cases n with
    | zero =>
      simp only [List.take_zero, show 0 < stray r + 1 + R.length by omega, decide_true,
        Bool.or_true, cul]
      rw [ite_eq_right (by omega), ite_eq_right (by simp)]
      exact cul_rest K V VB CV UL hK hV hVB hCV hUL xs hb pos written hi hinv hhi
    | succ n =>
      have hp : pos < xs.length := by
        have := congrArg List.length hz; simp at this; omega
      obtain ⟨c1, c2, -⟩ := cont_head b r hc
      have h' := rreach_error8 (k := 0) hb h rfl hp (by rw [Nat.add_zero, ← hz]; exact c1)
      rw [Nat.add_zero, ← hz, c2] at h'
      have h'' : RReach xs (pos + 1) (written + 1) := h'
      have hi2 := rreach_inv xs _ _ h''
      simp only [List.range'_succ, List.cons_append, List.take_succ_cons, cul]
      rw [ite_eq_right (by omega), ← hz, c2]
      simp only [Nat.lt_irrefl, ↓reduceIte]
      rw [show decide (n + 1 < stray r + 1 + R.length) = decide (n < stray r + R.length) from
        decide_eq_decide.mpr (by omega)]
      refine ih (stray r) n (pos + 1) (written + 1) _ rfl (by rw [← List.drop_drop, ← hz]; rfl) h''
        (by omega) (by omega) ?_
      intro n' hi' h0 h1 h2
      have := hR n' hi' (by omega) (by simpa [Nat.add_assoc, Nat.add_comm 1] using h1) h2
      simpa [Nat.add_assoc, Nat.add_comm 1] using this

theorem valid8_append (a b : List Nat) (ha : ValidExact.Valid8 a) (hb : ValidExact.Valid8 b) :
    ValidExact.Valid8 (a ++ b) := by
  unfold ValidExact.Valid8 at *
  rw [ValidExact.run_append, ha, hb]

/-- Nothing recorded and `more_errors` clear: the rest is valid. -/
theorem locF_clean (V : List Nat → VRes) (hV : VSpec2 V) (xs : List Nat) (hb : Bytes xs) :
    ∀ f pos (d : Nat × Nat) m, 4 ≤ d.2 → xs.length - pos < f →
      (locF V xs f pos d m).1 = [] → (locF V xs f pos d m).2 = false →
      ValidExact.Valid8 (xs.drop pos) := by
  intro f
  induction f with
  | zero => intro _ _ _ _ h; omega
  | succ f ih =>
    intro pos d m hst hf h1 h2
    by_cases hne : xs.drop pos = []
    · rw [hne]; rfl
    have hp : pos < xs.length := by
      refine Nat.lt_of_not_le fun h' => hne ?_; simpa using h'
    by_cases hdense : 2 ≤ d.1 ∧ 16 ≤ m
    · simp only [locF, hne, hdense, and_self, ite_true, ite_false, Bool.or_eq_false_iff] at h1 h2
      obtain ⟨t1, -, -⟩ := stretch_spec (xs.drop pos) d.2 hst hne
      have hv := ih _ _ _ (nextDens_ge d hst) (by omega) h1 h2.2
      rw [← List.drop_drop] at hv
      have := valid8_append _ _ (saw_valid _ h2.1) hv
      rwa [List.take_append_drop] at this
    by_cases hok : (V (xs.drop pos)).ok = true
    · exact ((hV.1 (xs.drop pos) (bytes_drop hb pos) hne).1 hok).1
    · by_cases hfb : (V (xs.drop pos)).verr = false ∨ (xs.drop pos).length ≤ (V (xs.drop pos)).p
      · simp only [locF, hne, hdense, hok, hfb, ite_true, ite_false, reduceCtorEq] at h2
      · simp only [locF, hne, hdense, hok, hfb, ite_false] at h1
        simp at h1

/-- Invariant of `convert_using_locations` on the offsets recorded from `pos`
on (at most `16 - m` of them after the first `m`, `more_errors` set when some
are left out):
it returns `count xs` and every store ends inside it. Along the way the
guards of src/utf8_to_utf16_with_replacement.inl.h:219 and :233 never fire (`err ≥ pos`, `err < length`,
`pos ≤ length`). -/
theorem cul_inv (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
    (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (hK : BSpec K) (hV : VSpec2 V) (hVB : VBSpec VB)
    (hCV : CVSpec CV) (hUL : ULSpec UL)
    (xs : List Nat) (hb : Bytes xs) :
    ∀ f m (d : Nat × Nat) n pos written hi, 4 ≤ d.2 → n ≤ 16 - m → RReach xs pos written →
      pos ≤ xs.length → hi ≤ count xs → xs.length - pos < f →
      (cul K V VB CV UL xs ((locF V xs f pos d m).1.take n)
        ((locF V xs f pos d m).2 || decide (n < (locF V xs f pos d m).1.length)) pos written hi).1 = count xs ∧
      (cul K V VB CV UL xs ((locF V xs f pos d m).1.take n)
        ((locF V xs f pos d m).2 || decide (n < (locF V xs f pos d m).1.length)) pos written hi).2 ≤ count xs := by
  intro f
  induction f with
  | zero => intro _ _ _ _ _ _ _ _ _ _ _ h; omega
  | succ f ih =>
    intro m d n pos written hi hst hn h hpos hhi hf
    have hinv := rreach_inv xs pos written h
    have hrest := cul_rest K V VB CV UL hK hV hVB hCV hUL xs hb pos written hi hinv hhi
    by_cases hne : xs.drop pos = []
    · have e : locF V xs (f + 1) pos d m = ([], false) := by simp only [locF, hne, ite_true]
      rw [e]
      have hp : xs.length ≤ pos := by simpa using hne
      rw [hne, count_nil] at hinv
      simp only [List.take_nil, List.length_nil, Bool.false_or, cul]
      simp [show ¬ xs.length < pos by omega, show ¬ pos < xs.length by omega]
      omega
    have hp : pos < xs.length := by
      refine Nat.lt_of_not_le fun h' => hne ?_; simpa using h'
    have hlast : ValidExact.Valid8 (xs.drop pos) →
        (cul K V VB CV UL xs [] false pos written hi).1 = count xs ∧
        (cul K V VB CV UL xs [] false pos written hi).2 ≤ count xs := by
      intro hv
      simp only [cul]
      rw [ite_eq_right (by omega), ite_eq_left trivial, ite_eq_left hp]
      have := (hCV _ hv).2
      rw [(hCV _ hv).1, ← count_of_valid8 _ hv] at *
      exact ⟨hinv, by simp only; omega⟩
    by_cases hn0 : n = 0
    · subst hn0
      rw [List.take_zero]
      cases hm : ((locF V xs (f + 1) pos d m).2 ||
          decide (0 < (locF V xs (f + 1) pos d m).1.length))
      · simp only [Bool.or_eq_false_iff, decide_eq_false_iff_not, Nat.not_lt, Nat.le_zero,
          List.length_eq_zero_iff] at hm
        exact hlast (locF_clean V hV xs hb _ pos d m hst hf hm.2 hm.1)
      · simp only [cul]
        rw [ite_eq_right (by omega), ite_eq_right (by simp)]
        exact hrest
    have hdense : ¬ (2 ≤ d.1 ∧ 16 ≤ m) := by omega
    obtain ⟨s1, s2⟩ := hV.1 (xs.drop pos) (bytes_drop hb pos) hne
    by_cases hok : (V (xs.drop pos)).ok = true
    · have e : locF V xs (f + 1) pos d m = ([], false) := by simp only [locF, hne, hdense, hok, ite_true, ite_false]
      rw [e]
      simpa using hlast (s1 hok).1
    have hok' : (V (xs.drop pos)).ok = false := by simpa using hok
    by_cases hfb : (V (xs.drop pos)).verr = false ∨ (xs.drop pos).length ≤ (V (xs.drop pos)).p
    · have e : locF V xs (f + 1) pos d m = ([], true) := by
        simp only [locF, hne, hdense, hok', hfb, ite_true, ite_false, Bool.false_eq_true]
      rw [e]
      simp only [List.take_nil, Bool.true_or, cul]
      rw [ite_eq_right (by omega), ite_eq_right (by simp)]
      exact hrest
    have hverr : (V (xs.drop pos)).verr = true := by
      cases e : (V (xs.drop pos)).verr
      · exact absurd (Or.inl e) hfb
      · rfl
    have hlt : (V (xs.drop pos)).p < (xs.drop pos).length := by
      have := fun hh => hfb (Or.inr hh); omega
    obtain ⟨hv8, -, hd⟩ := s2 hok' hverr hlt
    rw [List.drop_drop] at hd
    have e : locF V xs (f + 1) pos d m =
        (let q := pos + (V (xs.drop pos)).p + msub (xs.drop (pos + (V (xs.drop pos)).p))
         let s := stray (xs.drop q)
         let rest := locF V xs f (q + s) (addPrefix d (V (xs.drop pos)).p (V (xs.drop pos)).u) (m + 1 + s)
         ((pos + (V (xs.drop pos)).p) :: (List.range' q s ++ rest.1), rest.2)) := by
      simp only [locF, hne, hdense, hok', hfb, ite_false, Bool.false_eq_true]
    rw [e]
    generalize hP : (V (xs.drop pos)).p = p at *
    simp only
    have hlt' : pos + p < xs.length := by simp at hlt; omega
    have h' := rreach_error8 hb h hv8 hlt' hd
    have hsub := subpart_of_none (xs.drop (pos + p)) (bytes_drop hb _)
      (by intro hh; have := congrArg List.length hh; simp at this; omega) hd
    have hi2 := rreach_inv xs _ _ h'
    cases n with
    | zero => exact absurd rfl hn0
    | succ n =>
      simp only [List.take_succ_cons, List.length_cons, Nat.add_lt_add_iff_right, cul]
      rw [ite_eq_right (by omega)]
      have hgap : (if pos < pos + p then written + (CV ((xs.drop pos).take (pos + p - pos))).1
          else written) = written + L (((xs.drop pos).take p).map w16) := by
        split
        · rw [show pos + p - pos = p by omega, (hCV _ hv8).1]
        · rw [show p = 0 by omega]; rfl
      have hgap2 : (if pos < pos + p then max hi (written + (CV ((xs.drop pos).take (pos + p - pos))).2)
          else hi) ≤ max hi (written + L (((xs.drop pos).take p).map w16)) := by
        split
        · rw [show pos + p - pos = p by omega]; have := (hCV _ hv8).2; omega
        · omega
      rw [hgap]
      have hq : pos + p + msub (xs.drop (pos + p)) ≤ xs.length := by
        have := hsub.2.2; simp at this; omega
      have hsl := stray_le (xs.drop (pos + p + msub (xs.drop (pos + p))))
      rw [List.length_drop] at hsl
      rw [List.length_append, List.length_range']
      refine cul_stray K V VB CV UL hK hV hVB hCV hUL xs hb _ _ _ _ n _ _ _ rfl rfl h' hq (by omega) ?_
      intro n' hi' h0 h1 h2
      exact ih _ _ n' _ _ _ (addPrefix_ge d _ _ hst) (by omega) h1 (by omega) h2 (by have := hsub.2.1; omega)

/-- **(b)+(d), `convert_utf8_to_utf16_with_replacement`.** With the locations
of `utf16_length_from_utf8_with_replacement` on the same input, the
conversion returns `count xs`, the buffer size (`ReplacementMore.lenRepl_eq`),
and every store ends inside it. -/
theorem convertRepl_safe (K : List Nat → BRes) (V : List Nat → VRes) (VB : List Nat → Bool)
    (CV : List Nat → Nat × Nat) (UL : List Nat → Nat) (hK : BSpec K) (hV : VSpec2 V) (hVB : VBSpec VB)
    (hCV : CVSpec CV) (hUL : ULSpec UL)
    (xs : List Nat) (hb : Bytes xs) :
    (convertRepl K V VB CV UL xs).1 = count xs ∧ (convertRepl K V VB CV UL xs).2 ≤ count xs := by
  unfold convertRepl
  simp only
  split
  · rename_i h
    have hv := locF_clean V hV xs hb _ 0 _ 0 (by decide) (by omega) h.1 h.2
    rw [List.drop_zero] at hv
    rw [(hCV _ hv).1, count_of_valid8 _ hv]
    exact ⟨rfl, (hCV _ hv).2⟩
  · exact cul_inv K V VB CV UL hK hV hVB hCV hUL xs hb _ 0 (0, 1024) 16 0 0 0 (by decide)
      (by omega) RReach.start (Nat.zero_le _) (Nat.zero_le _) (by omega)

end SafetyMargins.ReplacementRest
