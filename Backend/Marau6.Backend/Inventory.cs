namespace Marau6;

public static class Inventory
{
    public const int ScrapKind = 2;
    public const int ObjectiveKind = 4;
    const int MedkitCost = 2, AmmoCost = 2;
    public static bool Accepts(int slot, int kind) =>
        slot is >= 100 and < 132 || slot is >= 0 and < 8 || slot is 8 or 9 && kind is not (0 or ObjectiveKind) || slot == 10 && kind == 0;

    static Profile RequireBase(State s, int number, int revision)
    {
        var profile = Profiles.Get(s, number);
        Require(profile.Revision == revision, "Versão antiga: atualize a base");
        Require(!s.Raids.Any(r => !r.Closed && r.Participants.Any(x => x.Profile == number && x.Outcome == "active")),
            "Equipamento reservado na partida");
        return profile;
    }

    public static object CraftMedkit(State state, CraftCommand command)
    {
        var profile = RequireBase(state, command.Profile, command.Revision);
        return Fabricate(state, profile, MedkitCost, 1);
    }

    public static object UnlockAmmoRecipe(State state, CraftCommand command)
    {
        var profile = RequireBase(state, command.Profile, command.Revision);
        Require(!profile.AmmoRecipeUnlocked, "Receita de munição já desbloqueada");
        var module = profile.Items.Where(i => i.Kind == ObjectiveKind && i.Slot is >= 100 and < 132)
            .MinBy(i => i.Slot);
        Require(module != null, "Coloque um módulo de navegação na stash");
        Spend(state, profile, module!);
        profile.AmmoRecipeUnlocked = true;
        profile.Revision++;
        return profile;
    }

    public static object CraftAmmo(State state, CraftCommand command)
    {
        var profile = RequireBase(state, command.Profile, command.Revision);
        Require(profile.AmmoRecipeUnlocked, "Desbloqueie a receita de munição na bancada");
        return Fabricate(state, profile, AmmoCost, 3);
    }

    static Profile Fabricate(State state, Profile profile, int cost, int kind)
    {
        var parts = profile.Items.Where(i => i.Kind == ScrapKind && i.Slot is >= 100 and < 132)
            .OrderBy(i => i.Slot).Take(cost).ToArray();
        Require(parts.Length == cost, "São necessárias duas peças na stash");
        foreach (var part in parts) Spend(state, profile, part);
        profile.Items.Add(new Item { Id = Guid.NewGuid(), Kind = kind, Owner = profile.Id.ToString(), Slot = parts[0].Slot });
        profile.Revision++;
        return profile;
    }

    static void Spend(State state, Profile profile, Item item)
    {
        Require(state.ConsumedItems.Add(item.Id), "Item já consumido");
        profile.Items.Remove(item);
    }

    public static object Move(State s, MoveCommand c)
    {
        var p = RequireBase(s, c.Profile, c.Revision);
        var i = p.Items.SingleOrDefault(x => x.Id == c.Item) ?? throw new Conflict("Item não pertence ao perfil");
        Require(i.Slot != c.Destination, "Destino incompatível");
        var other = p.Items.SingleOrDefault(x => x.Slot == c.Destination);
        if(i.Kind==3 && other?.Kind==0)
        {
            Require(other.Reserve<=100, "Reserva cheia: caixa de 20 deve caber inteira (limite 120)");
            Require(!s.ConsumedItems.Contains(i.Id), "Munição já consumida");
            other.Reserve+=20;p.Items.Remove(i);s.ConsumedItems.Add(i.Id);p.Revision++;return p;
        }
        Require(Accepts(c.Destination, i.Kind), "Destino incompatível");
        Require(other == null || Accepts(i.Slot, other.Kind), "Troca incompatível");
        if (other != null) other.Slot = i.Slot;
        i.Slot = c.Destination; p.Revision++; return p;
    }
    static void Require(bool valid,string message){if(!valid)throw new Conflict(message);}
}
