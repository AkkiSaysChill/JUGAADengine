#include "engine/tools/PhysicsPanel.h"
#include "engine/BulletDebugDrawer.h"
#include "engine/Engine.h"
#include "engine/PhysicsDiagnostics.h"
#include "engine/PhysicsSystem.h"
#include "engine/Profiler.h"
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace {

bool ContainsCaseInsensitive(const char *haystack, const char *needle) {
  if (!needle || needle[0] == '\0') {
    return true;
  }
  if (!haystack) {
    return false;
  }
  for (const char *h = haystack; *h != '\0'; ++h) {
    const char *hIt = h;
    const char *nIt = needle;
    while (*hIt != '\0' && *nIt != '\0' &&
           std::tolower(static_cast<unsigned char>(*hIt)) ==
               std::tolower(static_cast<unsigned char>(*nIt))) {
      ++hIt;
      ++nIt;
    }
    if (*nIt == '\0') {
      return true;
    }
  }
  return false;
}

bool MatchesBodyFilter(const RigidBodySnapshot &b, int classFilter,
                       const char *search) {
  if (classFilter == 1 && b.classification != BodyClassification::Dynamic) {
    return false;
  }
  if (classFilter == 2 && b.classification != BodyClassification::Static) {
    return false;
  }
  if (classFilter == 3 && b.classification != BodyClassification::Kinematic) {
    return false;
  }
  if (search && search[0] != '\0') {
    if (!ContainsCaseInsensitive(b.displayName.data(), search) &&
        !ContainsCaseInsensitive(b.shapeTypeName, search)) {
      return false;
    }
  }
  return true;
}

} // namespace

void PhysicsPanel::Draw(bool *pOpen) {
  if (!ImGui::Begin("Physics", pOpen)) {
    ImGui::End();
    return;
  }

  if (!m_engine) {
    ImGui::TextDisabled("PhysicsPanel not attached to an Engine instance.");
    ImGui::End();
    return;
  }

  PhysicsSystem &physics = m_engine->GetPhysicsSystem();
  BulletDebugDrawer &drawer = physics.GetDebugDrawer();
  const ProfilerFrameData &frame = Profiler::Get().GetLastFrame();

  const bool shouldCollectContacts = m_contactsExpanded && m_captureContacts;
  CollectPhysicsDiagnostics(physics, m_snapshot, shouldCollectContacts);
  const PhysicsWorldStats &stats = m_snapshot.stats;

  // --------------------------------------------------------------------------
  // 1. OVERVIEW
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Overview", ImGuiTreeNodeFlags_DefaultOpen)) {
    const Vector3 grav = physics.GetGravityVector();

    if (ImGui::BeginTable("PhysicsOverviewTbl", 2,
                          ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Physics World");
      ImGui::TableSetColumnIndex(1);
      ImGui::TextUnformatted(stats.worldInitialized ? "Initialized"
                                                    : "Uninitialized");

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Rigid Bodies (Total / Active / Sleeping)");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d total | %d active | %d sleeping", stats.totalRigidBodies,
                  stats.activeRigidBodies, stats.sleepingRigidBodies);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Body Breakdown (Static / Dyn / Kin)");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d static | %d dynamic | %d kinematic", stats.staticBodies,
                  stats.dynamicBodies, stats.kinematicBodies);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Collision Objects & Shapes");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d objects | %d unique shapes (%d instances)",
                  stats.totalCollisionObjects, stats.uniqueCollisionShapes,
                  stats.totalShapeInstances);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Constraints / Manifolds / Contacts");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("%d constraints | %d manifolds | %d contact pts",
                  stats.constraintCount, stats.manifoldCount,
                  stats.activeContactPoints);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Broadphase Overlapping Pairs");
      ImGui::TableSetColumnIndex(1);
      if (stats.overlappingPairs >= 0) {
        ImGui::Text("%d pairs", stats.overlappingPairs);
      } else {
        ImGui::TextDisabled("Unavailable");
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Gravity Vector");
      ImGui::TableSetColumnIndex(1);
      ImGui::Text("(%.2f, %.2f, %.2f)", grav.x, grav.y, grav.z);

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Simulation Timestep");
      ImGui::TableSetColumnIndex(1);
      const float fixedTs = physics.GetFixedTimeStep();
      if (!stats.worldInitialized) {
        ImGui::TextDisabled("Unavailable");
      } else if (physics.HasStepped()) {
        ImGui::Text("Substep %.4f s (1/%.0f Hz) | Last dt %.4f s", fixedTs,
                    (fixedTs > 0.0f) ? (1.0f / fixedTs) : 0.0f,
                    physics.GetLastStepDeltaTime());
      } else {
        ImGui::Text("Substep %.4f s (1/%.0f Hz) | Last dt N/A (not stepped)",
                    fixedTs, (fixedTs > 0.0f) ? (1.0f / fixedTs) : 0.0f);
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Physics Update CPU Time");
      ImGui::TableSetColumnIndex(1);
      if (frame.physicsUpdateCalls > 0) {
        ImGui::Text("%.3f ms CPU (%d call%s)", frame.physicsUpdateMs,
                    frame.physicsUpdateCalls,
                    frame.physicsUpdateCalls == 1 ? "" : "s");
      } else {
        ImGui::TextDisabled("Not run this frame");
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Bullet stepSimulation CPU Time");
      ImGui::TableSetColumnIndex(1);
      if (frame.physicsUpdateCalls > 0) {
        ImGui::Text("%.3f ms CPU", frame.bulletStepMs);
      } else {
        ImGui::TextDisabled("Not run this frame");
      }

      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Debug Drawing State");
      ImGui::TableSetColumnIndex(1);
      if (!drawer.HasAnyDebugDraw()) {
        ImGui::TextUnformatted("Disabled");
      } else if (frame.physicsDebugExecuted) {
        ImGui::Text("Enabled | %.3f ms CPU | %llu draws | %llu lines | %llu tris",
                    frame.physicsDebugMs,
                    static_cast<unsigned long long>(frame.physicsDebugDrawCalls),
                    static_cast<unsigned long long>(
                        drawer.GetLastDebugLineCount()),
                    static_cast<unsigned long long>(frame.physicsDebugTriangles));
      } else {
        ImGui::Text("Enabled (pending draw)");
      }

      const RenderPassStats &debug3DPass =
          frame.passes[static_cast<size_t>(RenderPassId::Debug3D)];
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted("Debug3D Render Pass (CPU / GPU)");
      ImGui::TableSetColumnIndex(1);
      if (!debug3DPass.executed) {
        ImGui::TextDisabled("Did not execute this frame");
      } else if (!frame.gpuTimerSupported) {
        ImGui::Text("%.3f ms CPU | GPU Unsupported", debug3DPass.cpuMs);
      } else if (!debug3DPass.gpuValid) {
        ImGui::Text("%.3f ms CPU | GPU Pending...", debug3DPass.cpuMs);
      } else {
        ImGui::Text("%.3f ms CPU | %.3f ms GPU", debug3DPass.cpuMs,
                    debug3DPass.gpuMs);
      }

      ImGui::EndTable();
    }
  }

  // --------------------------------------------------------------------------
  // 2. GRAVITY
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Gravity", ImGuiTreeNodeFlags_DefaultOpen)) {
    if (!stats.worldInitialized) {
      ImGui::TextDisabled("Physics world not initialized.");
    } else {
      Vector3 currentGravity = physics.GetGravityVector();
      float gravArr[3] = {currentGravity.x, currentGravity.y, currentGravity.z};
      if (ImGui::DragFloat3("Gravity (X, Y, Z)", gravArr, 0.25f, -200.0f,
                            200.0f, "%.2f")) {
        physics.SetGravity(Vector3{gravArr[0], gravArr[1], gravArr[2]});
      }
      if (ImGui::Button("Reset Gravity")) {
        physics.ResetGravity();
      }
      ImGui::SameLine();
      ImGui::TextDisabled("Default: (%.1f, %.1f, %.1f)",
                          PhysicsSystem::kDefaultGravity.x,
                          PhysicsSystem::kDefaultGravity.y,
                          PhysicsSystem::kDefaultGravity.z);
    }
  }

  // --------------------------------------------------------------------------
  // 3. RIGID BODIES
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Rigid Bodies",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::SetNextItemWidth(160.0f);
    ImGui::InputTextWithHint("##BodyFilter", "Filter name / shape...",
                             m_searchFilter.data(), m_searchFilter.size());
    ImGui::SameLine();
    const char *classOptions[] = {"All", "Dynamic", "Static", "Kinematic"};
    ImGui::SetNextItemWidth(110.0f);
    ImGui::Combo("##ClassFilter", &m_classFilter, classOptions, 4);

    // Filter indices locally on the stack without heap allocations for typical scenes,
    // using a lightweight static/reusable pattern or drawing direct if unfiltered.
    int selectedIdx = -1;
    const int totalBodies = static_cast<int>(m_snapshot.bodies.size());

    if (ImGui::BeginTable(
            "RigidBodiesTbl", 6,
            ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
                ImGuiTableFlags_SizingStretchProp,
            ImVec2(0.0f, 190.0f))) {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 48.0f);
      ImGui::TableSetupColumn("Name");
      ImGui::TableSetupColumn("Class", ImGuiTableColumnFlags_WidthFixed, 72.0f);
      ImGui::TableSetupColumn("Shape");
      ImGui::TableSetupColumn("Mass", ImGuiTableColumnFlags_WidthFixed, 56.0f);
      ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 72.0f);
      ImGui::TableHeadersRow();

      const bool hasFilter =
          (m_classFilter != 0 || m_searchFilter[0] != '\0');
      if (!hasFilter) {
        ImGuiListClipper clipper;
        clipper.Begin(totalBodies);
        while (clipper.Step()) {
          for (int row = clipper.DisplayStart; row < clipper.DisplayEnd;
               ++row) {
            const RigidBodySnapshot &b = m_snapshot.bodies[row];
            const bool isSelected = (b.runtimeId == m_selectedBodyId);
            if (isSelected) {
              selectedIdx = row;
            }

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            char idSel[32];
            std::snprintf(idSel, sizeof(idSel), "%d##rb_%d", b.runtimeId, row);
            if (ImGui::Selectable(idSel, isSelected,
                                  ImGuiSelectableFlags_SpanAllColumns)) {
              m_selectedBodyId = b.runtimeId;
              selectedIdx = row;
            }

            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(b.displayName.data());

            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(GetBodyClassificationName(b.classification));

            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(b.shapeTypeName);

            ImGui::TableSetColumnIndex(4);
            ImGui::Text("%.2f", b.mass);

            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted(b.isSleeping ? "Sleeping" : "Active");
          }
        }
      } else {
        for (int row = 0; row < totalBodies; ++row) {
          const RigidBodySnapshot &b = m_snapshot.bodies[row];
          if (b.runtimeId == m_selectedBodyId) {
            selectedIdx = row;
          }
          if (!MatchesBodyFilter(b, m_classFilter, m_searchFilter.data())) {
            continue;
          }
          const bool isSelected = (b.runtimeId == m_selectedBodyId);

          ImGui::TableNextRow();
          ImGui::TableSetColumnIndex(0);
          char idSel[32];
          std::snprintf(idSel, sizeof(idSel), "%d##rb_%d", b.runtimeId, row);
          if (ImGui::Selectable(idSel, isSelected,
                                ImGuiSelectableFlags_SpanAllColumns)) {
            m_selectedBodyId = b.runtimeId;
            selectedIdx = row;
          }

          ImGui::TableSetColumnIndex(1);
          ImGui::TextUnformatted(b.displayName.data());

          ImGui::TableSetColumnIndex(2);
          ImGui::TextUnformatted(GetBodyClassificationName(b.classification));

          ImGui::TableSetColumnIndex(3);
          ImGui::TextUnformatted(b.shapeTypeName);

          ImGui::TableSetColumnIndex(4);
          ImGui::Text("%.2f", b.mass);

          ImGui::TableSetColumnIndex(5);
          ImGui::TextUnformatted(b.isSleeping ? "Sleeping" : "Active");
        }
      }

      ImGui::EndTable();
    }

    // Ensure selection lookup also works if filtered out from visible rows
    if (m_selectedBodyId != -1 && selectedIdx == -1) {
      for (int row = 0; row < totalBodies; ++row) {
        if (m_snapshot.bodies[row].runtimeId == m_selectedBodyId) {
          selectedIdx = row;
          break;
        }
      }
      if (selectedIdx == -1) {
        m_selectedBodyId = -1;
      }
    }

    if (selectedIdx >= 0 && selectedIdx < totalBodies) {
      const RigidBodySnapshot &sel = m_snapshot.bodies[selectedIdx];
      char flagsBuf[128];
      FormatCollisionFlags(sel.collisionFlags, flagsBuf, sizeof(flagsBuf));

      ImGui::SeparatorText("Selected Body Details (Read-Only)");
      if (ImGui::BeginTable("SelectedBodyDetailTbl", 2,
                            ImGuiTableFlags_BordersInnerV |
                                ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("ID / Label");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("#%d (%s)", sel.runtimeId, sel.displayName.data());

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("Classification / Mass");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%s | %.3f kg",
                    GetBodyClassificationName(sel.classification), sel.mass);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("Collision Shape / Scale");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%s | Scale (%.2f, %.2f, %.2f)", sel.shapeTypeName,
                    sel.localScaling.x, sel.localScaling.y, sel.localScaling.z);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("World Position");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("(%.3f, %.3f, %.3f)", sel.position.x, sel.position.y,
                    sel.position.z);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("Linear Velocity");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("(%.3f, %.3f, %.3f)", sel.linearVelocity.x,
                    sel.linearVelocity.y, sel.linearVelocity.z);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("Angular Velocity");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("(%.3f, %.3f, %.3f)", sel.angularVelocity.x,
                    sel.angularVelocity.y, sel.angularVelocity.z);

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("Activation / Sleep");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%s (%s | %s)",
                    GetActivationStateName(sel.activationState),
                    sel.isActive ? "Active" : "Inactive",
                    sel.isSleeping ? "Sleeping" : "Awake");

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted("Collision Flags");
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%s (0x%X)", flagsBuf, sel.collisionFlags);

        ImGui::EndTable();
      }
      if (sel.visualizeDisabled) {
        ImGui::TextColored(
            ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
            "CF_DISABLE_VISUALIZE_OBJECT is set on this body.");
      }
      if (sel.hasConvexPolyhedronLimitation) {
        ImGui::TextColored(
            ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
            "ConvexHull lacks btConvexPolyhedron; wireframe draws edge ring "
            "only (use AABBs for accurate bounds).");
      }
      if (sel.hasNonUniformScaleLimitation) {
        ImGui::TextColored(
            ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
            "Non-uniform scaling on radial shape; Bullet wireframe uses "
            "primary axis radius.");
      }
    } else {
      ImGui::TextDisabled("Click a rigid body row to inspect details.");
    }
  }

  // --------------------------------------------------------------------------
  // 4. COLLISION SHAPES
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Collision Shapes")) {
    ImGui::Text("Unique Shapes: %d  |  Total Instances (incl. compound children): %d",
                stats.uniqueCollisionShapes, stats.totalShapeInstances);

    if (ImGui::BeginTable("CollisionShapesTbl", 3,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("Shape Type");
      ImGui::TableSetupColumn("Instances", ImGuiTableColumnFlags_WidthFixed,
                              75.0f);
      ImGui::TableSetupColumn("Wireframe Visualization Support");
      ImGui::TableHeadersRow();

      struct ShapeNoteRow {
        PhysicsShapeCategory cat;
        const char *note;
      };
      constexpr ShapeNoteRow kRows[] = {
          {PhysicsShapeCategory::Box, "Exact (world transform & scale)"},
          {PhysicsShapeCategory::Sphere,
           "Accurate (uniform scale; Bullet ignores Y/Z radius scale)"},
          {PhysicsShapeCategory::Capsule, "Exact (world transform & scale)"},
          {PhysicsShapeCategory::Cylinder,
           "Accurate (circular radius along primary axis)"},
          {PhysicsShapeCategory::ConvexHull,
           "Full faces if polyhedron built; otherwise vertex edge sequence"},
          {PhysicsShapeCategory::TriangleMesh,
           "Exact concave wireframe (all triangles)"},
          {PhysicsShapeCategory::StaticPlane,
           "Finite 40x40 m reference grid + plane normal"},
          {PhysicsShapeCategory::Compound, "Recursive child shapes"},
          {PhysicsShapeCategory::Cone, "Exact (world transform & scale)"},
          {PhysicsShapeCategory::ConvexTriangleMesh,
           "Exact mesh triangle wireframe"},
          {PhysicsShapeCategory::Other,
           "Fallback (check AABBs if shape lacks wireframe draw)"},
      };

      for (const ShapeNoteRow &row : kRows) {
        const int count = stats.shapeCounts[static_cast<size_t>(row.cat)];
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(GetPhysicsShapeCategoryName(row.cat));
        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%d", count);
        ImGui::TableSetColumnIndex(2);
        ImGui::TextUnformatted(row.note);
      }

      ImGui::EndTable();
    }

    if (stats.convexHullWithoutPolyhedronCount > 0) {
      ImGui::TextColored(
          ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
          "Limitation: %d Convex Hull shape(s) lack prebuilt "
          "btConvexPolyhedron; Bullet draws sequential point edges.",
          stats.convexHullWithoutPolyhedronCount);
    }
    if (stats.nonUniformScaledSphereCount > 0) {
      ImGui::TextColored(
          ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
          "Limitation: %d Sphere shape(s) have non-uniform scaling (unsupported "
          "by Bullet sphere collider).",
          stats.nonUniformScaledSphereCount);
    }
    if (stats.unsupportedShapeCount > 0) {
      ImGui::TextColored(
          ImVec4(1.0f, 0.8f, 0.3f, 1.0f),
          "Limitation: %d Empty/Other shape(s) may not draw wireframes.",
          stats.unsupportedShapeCount);
    }
  }

  // --------------------------------------------------------------------------
  // 5. CONTACTS
  // --------------------------------------------------------------------------
  m_contactsExpanded = ImGui::CollapsingHeader("Contacts");
  if (m_contactsExpanded) {
    ImGui::Checkbox("Capture Contact Point List", &m_captureContacts);
    ImGui::SameLine();
    ImGui::Text("Manifolds: %d | Contact Points: %d | Overlapping Pairs: %d",
                stats.manifoldCount, stats.activeContactPoints,
                stats.overlappingPairs >= 0 ? stats.overlappingPairs : 0);

    if (!m_captureContacts) {
      ImGui::TextDisabled("Contact point list capture is paused.");
    } else if (m_snapshot.contacts.empty()) {
      ImGui::TextDisabled("No active contact points this frame.");
    } else {
      const int totalContacts = static_cast<int>(m_snapshot.contacts.size());
      if (ImGui::BeginTable(
              "PhysicsContactsTbl", 5,
              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
                  ImGuiTableFlags_SizingStretchProp,
              ImVec2(0.0f, 170.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Pair");
        ImGui::TableSetupColumn("Pos (World B)");
        ImGui::TableSetupColumn("Normal (B)");
        ImGui::TableSetupColumn("Dist", ImGuiTableColumnFlags_WidthFixed,
                                62.0f);
        ImGui::TableSetupColumn("Impulse", ImGuiTableColumnFlags_WidthFixed,
                                68.0f);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(totalContacts);
        while (clipper.Step()) {
          for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const ContactPointSnapshot &cp = m_snapshot.contacts[i];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::Text("%s <-> %s", cp.bodyAName.data(), cp.bodyBName.data());

            ImGui::TableSetColumnIndex(1);
            ImGui::Text("(%.2f, %.2f, %.2f)", cp.positionWorldOnB.x,
                        cp.positionWorldOnB.y, cp.positionWorldOnB.z);

            ImGui::TableSetColumnIndex(2);
            ImGui::Text("(%.2f, %.2f, %.2f)", cp.normalWorldOnB.x,
                        cp.normalWorldOnB.y, cp.normalWorldOnB.z);

            ImGui::TableSetColumnIndex(3);
            ImGui::Text("%.4f", cp.distance);

            ImGui::TableSetColumnIndex(4);
            ImGui::Text("%.3f", cp.appliedImpulse);
          }
        }

        ImGui::EndTable();
      }
    }
  }

  // --------------------------------------------------------------------------
  // 6. DEBUG CONTROLS
  // --------------------------------------------------------------------------
  if (ImGui::CollapsingHeader("Debug Controls",
                              ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::Checkbox("Collision Shapes (Wireframes)", &drawer.showWireframes);
    ImGui::Checkbox("World Bounding Boxes (AABBs)", &drawer.showAABBs);
    ImGui::Checkbox("Contact Points", &drawer.showContactPoints);
    ImGui::Checkbox("Contact Normals", &drawer.showContactNormals);
    if (drawer.showContactNormals) {
      ImGui::SliderFloat("Contact Normal Length", &drawer.contactNormalLength,
                         0.1f, 5.0f, "%.2f");
    }
    ImGui::Checkbox("Constraints & Limits", &drawer.showConstraints);
    ImGui::Checkbox("Depth-Tested Debug Lines", &drawer.depthTestEnabled);

    if (ImGui::Button("Reset Physics Debug")) {
      drawer.Reset();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Zero traversal overhead when all toggles are off.");
  }

  ImGui::End();
}
