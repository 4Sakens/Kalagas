package kalagas;

import com.badlogic.gdx.ApplicationAdapter;
import com.badlogic.gdx.utils.ScreenUtils;
import com.github.xpenatan.gdx.teavm.backends.web.WebApplication;
import com.github.xpenatan.gdx.teavm.backends.web.WebApplicationConfiguration;

public final class WebLauncher {
    public static void main(String[] args) {
        var config = new WebApplicationConfiguration("canvas");
        config.width = 0; // 0 fills the window
        config.height = 0;
        new WebApplication(new Placeholder(), config);
    }

    /** Replace this with the game's own ApplicationListener: the class its AndroidLauncher passes to initialize(). */
    static final class Placeholder extends ApplicationAdapter {
        @Override
        public void render() {
            ScreenUtils.clear(0.05f, 0.2f, 0.35f, 1);
        }
    }
}
