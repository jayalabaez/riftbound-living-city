#pragma once
#include "VoyagerCityLife.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Misc/Crc.h"

// Schema 10. One file and one ordered write. Only plain data crosses the
// worker boundary. Keep the original reflected CityArchives for older saves.
namespace VoyagerCityPayload
{
    constexpr uint32 Magic = 0x31414356; // VCA1
    constexpr int32 MaxRaw = 4*1024*1024;
    constexpr int32 MaxPacked = MaxRaw*2;
    constexpr int32 RecordHeader = 5*sizeof(int32);

    inline bool Append(TArray<uint8>& Bytes, TArray<FVoyagerCityArchive>& Cities)
    {
        if (Cities.IsEmpty()) return true;
        int64 Size = int64(Bytes.Num()) + sizeof(uint32)*2;
        for (const auto& City : Cities)
        {
            if (City.State.Num()>MaxRaw || City.PackedState.Len()>MaxPacked ||
                (!City.State.IsEmpty() && !City.PackedState.IsEmpty())) return false;
            Size += RecordHeader + City.State.Num() + City.PackedState.Len();
        }
        if (Size > MAX_int32) return false;
        const int32 Offset = Bytes.Num();
        Bytes.Reserve(int32(Size));
        FMemoryWriter Writer(Bytes,true);
        Writer.Seek(Offset);
        uint32 Tag = Magic;
        Writer << Tag;
        TArray<uint8> Text;
        for (auto& City : Cities)
        {
            int32 Raw=City.State.Num(), Packed=City.PackedState.Len();
            Writer << City.System << City.Planet << City.Site << Raw << Packed;
            if (Raw) Writer.Serialize(City.State.GetData(),Raw);
            if (Packed)
            {
                // PackedState is Base64. Refuse a lossy conversion.
                Text.SetNumUninitialized(Packed,EAllowShrinking::No);
                const TCHAR* Source=*City.PackedState;
                uint32 Bits=0;
                for(int32 I=0;I<Packed;++I)
                {
                    Bits |= uint32(Source[I]);
                    Text[I]=uint8(Source[I]);
                }
                if (Bits>127) return false;
                Writer.Serialize(Text.GetData(),Packed);
            }
        }
        uint32 Checksum=FCrc::MemCrc32(Bytes.GetData()+Offset,Bytes.Num()-Offset);
        Writer << Checksum;
        return !Writer.IsError() && Bytes.Num()==Size;
    }

    inline bool Read(FArchive& Ar, int32 Count, TArray<FVoyagerCityArchive>& Out)
    {
        const int64 Remaining=Ar.TotalSize()-Ar.Tell();
        if (Ar.IsError() || Count<1 || Remaining<8 || Remaining>MAX_int32 ||
            Count>(Remaining-8)/RecordHeader) return false;
        TArray<uint8> Data;
        Data.SetNumUninitialized(int32(Remaining)-4);
        Ar.Serialize(Data.GetData(),Data.Num());
        uint32 Expected=0;
        Ar << Expected;
        if (Ar.IsError() || Expected!=FCrc::MemCrc32(Data.GetData(),Data.Num())) return false;

        FMemoryReader Reader(Data,true);
        uint32 Tag=0;
        Reader << Tag;
        if (Tag!=Magic) return false;
        TArray<FVoyagerCityArchive> Result;
        for (int32 I=0;I<Count;++I)
        {
            if (Reader.TotalSize()-Reader.Tell()<RecordHeader) return false;
            auto& City=Result.AddDefaulted_GetRef();
            int32 Raw=0,Packed=0;
            Reader << City.System << City.Planet << City.Site << Raw << Packed;
            if (Reader.IsError() || Raw<0 || Raw>MaxRaw || Packed<0 || Packed>MaxPacked ||
                (Raw && Packed) || Raw+Packed>Reader.TotalSize()-Reader.Tell()) return false;
            if (Raw)
            {
                City.State.SetNumUninitialized(Raw);
                Reader.Serialize(City.State.GetData(),Raw);
            }
            if (Packed)
            {
                City.PackedState=FString(Packed,reinterpret_cast<const ANSICHAR*>(Data.GetData()+Reader.Tell()));
                Reader.Seek(Reader.Tell()+Packed);
            }
        }
        if (Reader.IsError() || !Reader.AtEnd()) return false;
        Out=MoveTemp(Result);
        return true;
    }
}
