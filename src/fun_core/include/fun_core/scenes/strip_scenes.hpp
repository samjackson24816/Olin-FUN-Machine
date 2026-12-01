#pragma once

#include "fun_core/scene.hpp"

namespace fun_core
{

class PressTheButtonScene : public Scene
{
public:
  using Scene::Scene;

  void enter() override;
  void on_button(int id, bool pressed) override;
};

class StartupSequenceScene : public Scene
{
public:
  using Scene::Scene;

  void enter() override;
  void tick() override;

private:
  double chase_until_ = 0.0;
};

class DollarEaterScene : public Scene
{
public:
  using Scene::Scene;

  void enter() override {}
  void on_button(int id, bool pressed) override;

private:
  bool accepted_ = false;
};

}  // namespace fun_core
