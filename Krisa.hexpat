#include <std/io.pat>

enum SerializationVersion : u32
{
    SV_Initial = 0,
    SV_Added_Door_OffMeshConnections = 1,
    SV_Changed_Assets_HandlesToIds = 2,

    // Do not change
    SV_LatestPlusOne,
    SV_Latest = SerializationVersion::SV_LatestPlusOne - 1,
};

namespace glm
{
    struct vec2
    {
        float X;
        float Y;
    };

    struct vec3
    {
        float X;
        float Y;
        float Z;
    };

    struct vec4
    {
        float X;
        float Y;
        float Z;
        float W;
    };

    struct quat
    {
        float X;
        float Y;
        float Z;
        float W;
    };

    struct mat4x4
    {
        glm::vec4 Column1;
        glm::vec4 Column2;
        glm::vec4 Column3;
        glm::vec4 Column4;
    };
}

struct Transform
{
    glm::vec3 Position;
    glm::quat Rotation;
    glm::vec3 Scale;
};

struct String
{
    u64 Size;
    u8 Chars[Size];
} [[format("FormatString")]];

fn FormatString(String string)
{
    return std::format("{}, \"{}\"", string.Size, string.Chars);
};

using AssetId = u64;
using AssetHandle = u32;
using AINodeIndex = u32;
using EntityHandle = u32;

enum AINodeType : u32
{
    AINodeType_Invalid = 0,
    AINodeType_Root = 1,
    AINodeType_Selector = 2,
    AINodeType_Sequence = 3,
    AINodeType_Idle = 4,
    AINodeType_Wander = 5,
};

struct AINode_Idle
{
    float Duration;
};

struct AINode_Wander
{
    float Speed;

    s32 WaypointCount;
    EntityHandle Waypoints[WaypointCount];
};

struct AINode
{
    AINodeType Type;

    AINodeIndex Index;
    AINodeIndex Parent;
    AINodeIndex NextSibling;
    AINodeIndex PrevSibling;
    AINodeIndex FirstChild;

    bool Overridable;
    glm::vec2 EditorPosition;

    match(Type)
    {
       (AINodeType::AINodeType_Idle): AINode_Idle Idle;
       (AINodeType::AINodeType_Wander): AINode_Wander Wander;
    }
};

struct BehaviourTreeTemplate
{
    u64 Id;
    String Name;
    AINodeIndex FurthermostNodeIndex;

    u64 NodeCount;
    AINode Nodes[NodeCount];
};


enum EntityType : u32
{
    EntityType_Nil,
    EntityType_Root,
    EntityType_Player,
    EntityType_Geometry,
    EntityType_Scientist,
    EntityType_Waypoint,
    EntityType_Door,
    EntityType_Room,
    EntityType_Count
};

bitfield EntityFlags
{
    padding : 4;
    EntityFlags_Prefab : 1;
    EntityFlags_PrefabInstance : 1;
    padding : 26;
};

bitfield EntityComponentFlags
{
    EntityComponent_Renderer : 1;
    EntityComponent_Rigidbody : 1;
    EntityComponent_AI : 1;
    padding : 29;
};

struct Graphics
{
    if (Version < SerializationVersion::SV_Changed_Assets_HandlesToIds)
    {
        AssetHandle ModelHandle;
        u64 MaterialsCount;
        AssetHandle MaterialsHandles[MaterialsCount];
    }
    else if (Version >= SerializationVersion::SV_Changed_Assets_HandlesToIds)
    {
        AssetId Model;
        u64 MaterialsCount;
        AssetId Materials[MaterialsCount];
    }
};


enum RigidbodyType : u32
{
    RigidbodyType_Static = 0,
    RigidbodyType_Kinematic = 1,
    RigidbodyType_Dynamic = 2,
};

enum ColliderType : u32
{
    ColliderType_Invalid = 0,
    ColliderType_Box = 1,
    ColliderType_Sphere = 2,
};

struct Collider
{
    ColliderType Type;

    glm::vec3 Center;

    match(Type)
    {
        (ColliderType::ColliderType_Box): glm::vec3 HalfSize;
        (ColliderType::ColliderType_Sphere): float Radius;
    }
};

struct Rigidbody
{
    RigidbodyType BodyType;
    Collider Collider;
};


struct AI
{
    bool IsActive;
    u64 TemplateId;

    u32 NodeOverridesCount;
    AINode NodeOverrides[NodeOverridesCount];
};


enum DoorType : u32
{
    DoorType_None,
    DoorType_Default,
    DoorType_RatDoor,
    DoorType_Count
};

enum RoomType : u32
{
    RoomType_None,
    RoomType_Count
};

enum OffMeshConnectionDirection : u8
{
    OffMeshConnectionDirection_Unidirectional = 0,
    OffMeshConnectionDirection_Bidirectional = 1,
};

struct Door
{
    DoorType Type;

    if (Version >= SerializationVersion::SV_Added_Door_OffMeshConnections)
    {
        float PointsRadius;
        glm::vec3 PointALocalPosition;
        glm::vec3 PointBLocalPosition;

        OffMeshConnectionDirection ConnectionDirection;
    }
};

struct Room
{
    RoomType Type;

    u32 VerticesCount;
    glm::vec3 Vertices[VerticesCount];
};

struct Entity
{
    EntityHandle Handle;
    
    String Name;

    EntityHandle Parent;
    EntityHandle FirstChild;
    EntityHandle PrevSibling;
    EntityHandle NextSibling;

    bool Enabled;
    
    EntityType Type;
    EntityFlags Flags;
    u64 PrefabId;


    Transform Transform;

    EntityComponentFlags Components;

    Graphics Graphics;
    Rigidbody Rigidbody;
    /*AI AI;

    match(Type)
    {
        (EntityType::EntityType_Door): Door Door;
        (EntityType::EntityType_Room): Room Room;
    }

    bool Alive;*/
};

enum AssetType : u32
{
    AssetType_None,
    AssetType_Shader,
    AssetType_Texture,
    AssetType_Material,
    AssetType_Mesh,
    AssetType_Model,
    AssetType_Prefab,
    AssetType_COUNT
};

struct Asset
{
    AssetType Type;
    AssetId Id;
    
    String Name;
    
    String FilePath;
        
    bool IsMutable;
    bool IsEngineAsset;
    
    if (Type == AssetType::AssetType_Prefab)
    {
        u32 EntityCount;
        Entity Entities[EntityCount];
    }
};

SerializationVersion Version @ 0x0;

Asset Prefab @ 0x4;
//Entity Entity @ 0x4;
//BehaviourTreeTemplate TreeTemlate @ 0x4;

SerializationVersion LatestVersion = SerializationVersion::SV_Latest [[export]];