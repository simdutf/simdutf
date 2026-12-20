import LinearTime.Base64
/-!
# The hypotheses on the kernel can be met

A scalar decoder satisfies `Kernel`, so the theorems of `Base64.lean` are not vacuous.
-/
namespace LinearTime

theorem run_ends (s : Input) (g : Bool) (cap : Nat) : ∀ d p q i o,
    (run s g fullOnly cap d p q i o).err = .ok →
    (run s g fullOnly cap d p q i o).pos = p ∨
      q < (run s g fullOnly cap d p q i o).pos ∧
        s ((run s g fullOnly cap d p q i o).pos - 1) = .sym := by
  intro d
  induction d with
  | zero => intro p q i o _; simp [run, fullOnly]
  | succ d ih =>
    intro p q i o
    have next : ∀ j, (run s g fullOnly cap d p (q + 1) j o).err = .ok →
        (run s g fullOnly cap d p (q + 1) j o).pos = p ∨
          q < (run s g fullOnly cap d p (q + 1) j o).pos ∧
            s ((run s g fullOnly cap d p (q + 1) j o).pos - 1) = .sym := by
      intro j h
      rcases ih p (q + 1) j o h with h | ⟨h, h'⟩
      · exact Or.inl h
      · exact Or.inr ⟨by omega, h'⟩
    unfold run
    simp only
    split
    · rename_i hs
      split
      · split
        · simp
        · dsimp only
          intro h
          right
          rcases ih (q + 1) (q + 1) 0 (o + 3) h with h | ⟨h, h'⟩
          · rw [h]; exact ⟨by omega, hs⟩
          · exact ⟨by omega, h'⟩
      · exact next (i + 1)
    · exact next i
    · split
      · exact next i
      · simp

/-- Decodes with the scalar loop; in garbage mode, stops after the first `=`. -/
def scalarDecode (s : Input) (g : Bool) (p w : Nat) (_ : Bool) : KRes :=
  if g = true ∧ findPad s p w < p + w then ⟨.ok, findPad s p w + 1 - p, 0⟩
  else
    let r := run s g fullOnly w w p p 0 0
    if r.err = .ok then ⟨.ok, r.pos - p, r.out⟩ else ⟨.other, 0, 0⟩

theorem findPad_hit (s : Input) : ∀ d p, findPad s p d < p + d → s (findPad s p d) = .pad
  | 0, p, h => by simp [findPad] at h
  | d + 1, p, h => by
    unfold findPad at h ⊢
    split
    · assumption
    · rename_i hs
      simp only [hs, ite_false] at h
      exact findPad_hit s d (p + 1) (by omega)

def scalarKernel (s : Input) (g : Bool) : Kernel s g where
  f := scalarDecode s g
  inp_le p w l := by
    have h1 := findPad_spec s w p
    have h2 := (run_spec s g fullOnly w w p p 0 0 (Nat.le_refl _) (by omega) (by omega) (by omega)).pos
    unfold scalarDecode
    split
    · dsimp only; omega
    · dsimp only; split <;> dsimp only <;> omega
  full p w := by
    have h1 := findPad_spec s w p
    have h2 := (run_spec s g fullOnly w w p p 0 0 (Nat.le_refl _) (by omega) (by omega) (by omega)).pos
    have h3 := (run_full s g w w p p 0 0 (Nat.le_refl _) (by omega) (by omega) (by omega)).2
    unfold scalarDecode
    split
    · rename_i h
      intro _ hn
      exact absurd ⟨h.1, by dsimp only; omega, by
        have e : p + (findPad s p w + 1 - p) - 1 = findPad s p w := by omega
        dsimp only; rw [e]; exact findPad_hit s w p h.2⟩ hn
    · rename_i hg
      have hfc := findPad_clear s g w p
      dsimp only
      split
      · rename_i he
        intro _ _
        have := h3 he
        have e : p + ((run s g fullOnly w w p p 0 0).pos - p) = (run s g fullOnly w w p p 0 0).pos := by
          omega
        dsimp only at this ⊢
        rw [e]
        refine ⟨by omega, ?_, (tight_of_few this.2.2).past g⟩
        intro hg'
        exact hfc.mono (by
          have : ¬ findPad s p w < p + w := fun h => hg ⟨hg', h⟩
          omega) hg'
      · simp
  ends p w := by
    have h1 := findPad_spec s w p
    have h2 := (run_spec s g fullOnly w w p p 0 0 (Nat.le_refl _) (by omega) (by omega) (by omega)).pos
    have h3 := run_ends s g w w p p 0 0
    unfold scalarDecode
    split
    · rename_i h
      intro _ hn
      exact absurd ⟨h.1, by dsimp only; omega, by
        have e : p + (findPad s p w + 1 - p) - 1 = findPad s p w := by omega
        dsimp only; rw [e]; exact findPad_hit s w p h.2⟩ hn
    · dsimp only
      split
      · rename_i he
        intro _ _
        have e : p + ((run s g fullOnly w w p p 0 0).pos - p) = (run s g fullOnly w w p p 0 0).pos := by
          omega
        dsimp only
        rw [e]
        rcases h3 he with h | ⟨_, h⟩
        · left; omega
        · exact Or.inr (Or.inr h)
      · simp

end LinearTime
