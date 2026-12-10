Scriptname DKS_GuestQuest extends Quest Hidden
{DovahHub Keepsakes (DKS-25): a guest invited by letter wanders the player's home while they visit. Four aliases, each
on the game's own DefaultSandboxCurrentLocation1024 package. The DLL fills one when the guest arrives and clears it
when they leave, and clears them all when a save loads.}

Function Fill(Int aiSlot, Actor akGuest)
    ReferenceAlias slot = GetAlias(aiSlot) as ReferenceAlias
    If slot && akGuest
        slot.ForceRefTo(akGuest)
        akGuest.EvaluatePackage()
    EndIf
EndFunction

Function Release(Int aiSlot)
    ReferenceAlias slot = GetAlias(aiSlot) as ReferenceAlias
    If slot
        Actor guest = slot.GetActorReference()
        slot.Clear()
        If guest
            guest.EvaluatePackage()
        EndIf
    EndIf
EndFunction
