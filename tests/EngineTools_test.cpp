#include "engine/BulletDebugDrawer.h"
#include "engine/Engine.h"
#include "engine/EngineTools.h"
#include "engine/LevelEditor.h"
#include "engine/PhysicsSystem.h"
#include "gtest/gtest.h"
#include <filesystem>

TEST(EngineToolsTest, DefaultFlagIsDisabledAndNoWindowInitIsSafe) {
  Engine engine;
  EXPECT_FALSE(engine.m_engineTools);

  EngineTools tools;
  EXPECT_FALSE(tools.IsInitialized());
  tools.Initialize(nullptr);
  EXPECT_FALSE(tools.IsInitialized());
  tools.Initialize(&engine); // No graphics window initialized in headless test
  EXPECT_FALSE(tools.IsInitialized());
  tools.Shutdown();
  EXPECT_FALSE(tools.IsInitialized());
}

TEST(BulletDebugDrawerTest, SyncsBulletDebugModeFlagsAndAttachesToWorld) {
  PhysicsSystem physics;
  btDiscreteDynamicsWorld *world = physics.GetDynamicsWorld();
  ASSERT_NE(world, nullptr);

  BulletDebugDrawer &drawer = physics.GetDebugDrawer();
  EXPECT_EQ(world->getDebugDrawer(), &drawer);
  EXPECT_FALSE(drawer.HasAnyDebugDraw());

  drawer.showWireframes = true;
  drawer.showAABBs = true;
  drawer.showContactPoints = true;
  drawer.showConstraints = true;
  drawer.SyncDebugMode();

  const int mode = drawer.getDebugMode();
  EXPECT_TRUE(drawer.HasAnyDebugDraw());
  EXPECT_NE(mode & btIDebugDraw::DBG_DrawWireframe, 0);
  EXPECT_NE(mode & btIDebugDraw::DBG_DrawAabb, 0);
  EXPECT_NE(mode & btIDebugDraw::DBG_DrawContactPoints, 0);
  EXPECT_NE(mode & btIDebugDraw::DBG_DrawConstraints, 0);
  EXPECT_NE(mode & btIDebugDraw::DBG_DrawConstraintLimits, 0);

  drawer.showContactPoints = false;
  drawer.showContactNormals = true;
  drawer.SyncDebugMode();
  EXPECT_NE(drawer.getDebugMode() & btIDebugDraw::DBG_DrawContactPoints, 0);

  drawer.showWireframes = false;
  drawer.showAABBs = false;
  drawer.showContactNormals = false;
  drawer.showConstraints = false;
  drawer.SyncDebugMode();
  EXPECT_FALSE(drawer.HasAnyDebugDraw());
  EXPECT_EQ(drawer.getDebugMode(), btIDebugDraw::DBG_NoDebug);
}

TEST(LevelEditorTest, PreservesWushangBinarySaveAndLoad) {
  namespace fs = std::filesystem;
  const fs::path tempFile =
      fs::temp_directory_path() / "jugaad_test_level.wushang";
  fs::remove(tempFile);

  std::vector<std::shared_ptr<GameObject>> objects;
  auto obj = std::make_shared<GameObject>();
  obj->typeID = 7;
  obj->position = {1.5f, 2.5f, -3.5f};
  obj->scale = {2.0f, 3.0f, 4.0f};
  obj->rotation = QuaternionFromEuler(0.1f, 0.2f, 0.3f);
  objects.push_back(obj);

  LevelEditor editor;
  editor.SaveLevel(tempFile.string(), objects);
  ASSERT_TRUE(fs::exists(tempFile));

  auto loaded = editor.LoadLevelData(tempFile.string());
  fs::remove(tempFile);

  ASSERT_EQ(loaded.size(), 1u);
  EXPECT_EQ(loaded[0].objectType, 7);
  EXPECT_FLOAT_EQ(loaded[0].position.x, 1.5f);
  EXPECT_FLOAT_EQ(loaded[0].position.y, 2.5f);
  EXPECT_FLOAT_EQ(loaded[0].position.z, -3.5f);
  EXPECT_FLOAT_EQ(loaded[0].scale.x, 2.0f);
  EXPECT_FLOAT_EQ(loaded[0].scale.y, 3.0f);
  EXPECT_FLOAT_EQ(loaded[0].scale.z, 4.0f);
}
