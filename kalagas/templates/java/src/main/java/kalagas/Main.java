package kalagas;

import org.teavm.jso.dom.html.HTMLDocument;

/** Entry point in the browser. Call the app's own logic classes from here and draw the result as HTML. */
public final class Main {
    public static void main(String[] args) {
        var document = HTMLDocument.current();
        var heading = document.createElement("h1");
        heading.setInnerText("{{TITLE}}");
        document.getBody().appendChild(heading);
    }
}
