#pragma once

class AActor;

namespace VoyagerDroppedWeapon
{
    // Presentation only. The server owns whether the shooter is disarmed.
    void Drop(AActor* Owner);
    void Stow(AActor* Owner,bool Stowed);
}
