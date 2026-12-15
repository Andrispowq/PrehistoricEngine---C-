#include "Prehistoric.h"
#include "GameLayer.h"

namespace FPS
{
    class FPSGameApp final : public Prehistoric::Application
    {
    public:
        FPSGameApp() : Application(false, true) { PushLayer(game); }

        ~FPSGameApp() override
        {
            // Release the scene before the engine tears down the renderer.
            layerStack.PopLayer(game);
            delete game;
        }

    private:
        GameLayer* game = new GameLayer();
    };
}

Prehistoric::Application* Prehistoric::CreateApplication()
{
    return new FPS::FPSGameApp();
}
