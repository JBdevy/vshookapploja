import XCTest
final class VisualTests: XCTestCase {
    private func start() -> XCUIApplication {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .landscapeRight
        let app = XCUIApplication(bundleIdentifier: "com.hookdeveloper.hookkeys")
        app.launchEnvironment["BRONZE_UI_TEST"] = "1"
        app.terminate(); app.launch()
        XCTAssertTrue(app.buttons["bronze.logo"].waitForExistence(timeout: 60))
        XCUIDevice.shared.orientation = .landscapeLeft
        Thread.sleep(forTimeInterval: 3)
        return app
    }
    private func capture(_ name: String) {
        let shot = XCTAttachment(screenshot: XCUIScreen.main.screenshot())
        shot.name = name; shot.lifetime = .keepAlways; add(shot)
    }
    func testConfigurationFits() throws {
        let app = start()
        app.buttons["Settings"].firstMatch.tap()
        XCTAssertTrue(app.buttons["Envelope"].waitForExistence(timeout: 5))
        for title in ["Envelope", "EQ", "Compressor", "Chorus", "Vibes", "Reverb", "Delay", "Arpeggiator", "Pulse"] {
            let button = app.buttons[title].firstMatch
            XCTAssertTrue(button.isHittable, title)
            button.tap()
            Thread.sleep(forTimeInterval: 0.4)
            capture("config-" + title)
            XCTAssertTrue(app.buttons["Voltar"].isHittable)
            XCTAssertEqual(app.scrollViews.count, 0, "Config must fit without vertical scrolling")
        }
        app.buttons["Voltar"].tap()
        app.buttons["Settings do aplicativo"].tap()
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "Dispositivos MIDI")).firstMatch.tap()
        capture("midi")
        app.buttons["bronze.settings.back"].tap()
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "Dispositivo de áudio")).firstMatch.tap()
        capture("audio")
    }
    func testSettingsCardGridAndSystemAudioOutput() throws {
        let app = start()
        app.buttons["Settings do aplicativo"].tap()
        let midi = app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "Dispositivos MIDI")).firstMatch
        let audio = app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "Dispositivo de áudio")).firstMatch
        let compatibility = app.descendants(matching: .any)["bronze.settings.compatibilityCard"].firstMatch
        let seamless = app.buttons["Troca de preset sem corte"]
        XCTAssertTrue(compatibility.waitForExistence(timeout: 5))
        for card in [audio, compatibility, seamless] {
            XCTAssertEqual(card.frame.height, midi.frame.height, accuracy: 1)
        }
        XCTAssertEqual(midi.frame.minX, compatibility.frame.minX, accuracy: 1)
        XCTAssertEqual(audio.frame.minX, seamless.frame.minX, accuracy: 1)
        XCTAssertEqual(midi.frame.minY, audio.frame.minY, accuracy: 1)
        XCTAssertEqual(compatibility.frame.minY, seamless.frame.minY, accuracy: 1)
        capture("settings-four-cards")
        audio.tap()
        let output = app.buttons["bronze.audio.output"]
        XCTAssertTrue(output.waitForExistence(timeout: 5))
        output.tap()
        let system = app.buttons.matching(NSPredicate(format: "label == %@ AND identifier != %@",
                                                       "Padrão do sistema", "bronze.audio.output")).firstMatch
        XCTAssertTrue(system.waitForExistence(timeout: 5))
        capture("audio-wired-or-system")
        system.tap()
        XCTAssertTrue(app.buttons["bronze.settings.back"].isHittable)
    }

    func testMobilePresetSwitchAndContact() throws {
        let app = start()
        let config = app.buttons["Settings do aplicativo"]
        config.tap()
        let lite = app.buttons["Modo Lite"]
        let seamless = app.buttons["Troca de preset sem corte"]
        let back = app.buttons["bronze.settings.back"]
        let contact = app.staticTexts["Contato — reivsoficial7@gmail.com"]
        XCTAssertTrue(contact.exists)
        XCTAssertLessThan(contact.frame.maxY, back.frame.minY + 1)
        XCTAssertTrue(lite.isHittable)
        XCTAssertTrue(seamless.isHittable)
        if seamless.value as? String != "Ativado" { seamless.tap() }
        if lite.value as? String != "Ativado" { lite.tap() }
        XCTAssertEqual(seamless.value as? String, "Ativado")
        XCTAssertEqual(lite.value as? String, "Ativado")
        back.tap()
        app.buttons["Pads - Efects"].tap()
        XCTAssertTrue(app.buttons["Pads 2"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["Pads 1"].isHittable)
        config.tap()
        lite.tap()
        XCTAssertEqual(seamless.value as? String, "Ativado")
        back.tap()
        XCTAssertTrue(app.buttons["Pads 1"].waitForExistence(timeout: 5))
    }

    func testPerformanceTapsAndHolds() throws {
        let app = start()
        XCTAssertFalse(app.buttons["bronze.keyboard.toggle"].exists)
        XCTAssertFalse(app.buttons["bronze.bank.4"].exists)
        for bank in 0..<4 {
            app.buttons["bronze.bank.\(bank)"].tap()
            XCTAssertEqual(app.buttons["bronze.bank.\(bank)"].value as? String, "Selecionado")
        }
        app.buttons["bronze.bank.0"].press(forDuration: 0.8)
        XCTAssertTrue(app.textFields["Nome"].waitForExistence(timeout: 3))
        app.buttons["Voltar"].tap()
        let moduleHeight = app.otherElements["Volume do módulo 1"].firstMatch.frame.height
        app.buttons["bronze.logo"].tap()
        XCTAssertEqual(app.otherElements["Volume do módulo 1"].firstMatch.frame.height, moduleHeight, accuracy: 1)
        app.buttons["bronze.logo"].tap()
        XCTAssertTrue(app.buttons["bronze.bank.0"].isHittable)
        let click = app.buttons["bronze.metronome"]
        let clickBefore = click.value as? String
        click.tap()
        XCTAssertNotEqual(click.value as? String, clickBefore)
        click.tap()
        XCTAssertEqual(click.value as? String, clickBefore)
        app.buttons["bronze.metronome"].press(forDuration: 0.8)
        XCTAssertTrue(app.buttons["Voltar"].waitForExistence(timeout: 3))
        app.buttons["Voltar"].tap()
        app.buttons["bronze.sound.6"].tap()
        XCTAssertTrue(app.buttons["Brake"].waitForExistence(timeout: 3))
        capture("organ-adaptive")
        app.buttons["Voltar"].tap()
        app.buttons["bronze.sound.7"].tap()
        XCTAssertTrue(app.buttons["OSC 1"].waitForExistence(timeout: 3))
        XCTAssertEqual(app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH %@", "bronze.synth.preset.")).count, 5)
        app.buttons["bronze.synth.preset.1"].tap()
        XCTAssertTrue(app.buttons["OSC 1"].exists)
        capture("synth-adaptive")
        app.buttons["bronze.synth.preset.1"].press(forDuration: 0.8)
        XCTAssertTrue(app.textFields["Nome"].waitForExistence(timeout: 3))
        app.buttons["Cancelar"].tap()
        app.buttons["Voltar"].tap()
        app.buttons["bronze.sound.0"].tap()
        XCTAssertTrue(app.buttons["Voltar"].waitForExistence(timeout: 3))
        app.buttons["Voltar"].tap()
        app.buttons["Settings"].firstMatch.tap()
        app.buttons["User"].firstMatch.tap()
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "Velocity")).firstMatch.tap()
        XCTAssertTrue(app.buttons["Soft"].waitForExistence(timeout: 3))
        XCTAssertFalse(app.buttons["MIDI / Saída"].exists)
        XCTAssertFalse(app.buttons["Glide"].exists)
        XCTAssertFalse(app.staticTexts["Limite Velocity"].exists)
        capture("velocity-graph")
    }
    func testSynthEditingAndVelocity() throws {
        let app = start()
        app.buttons["bronze.sound.7"].tap()
        let preset = app.buttons["bronze.synth.preset.1"]
        XCTAssertTrue(preset.waitForExistence(timeout: 5))
        preset.tap()
        preset.press(forDuration: 1.1)
        XCTAssertTrue(app.textFields["Nome"].waitForExistence(timeout: 5))
        app.buttons["Cancelar"].tap()
        app.buttons["Voltar"].tap()
        app.buttons["Settings"].firstMatch.tap()
        app.buttons["User"].firstMatch.tap()
        app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "Velocity")).firstMatch.tap()
        XCTAssertTrue(app.buttons["Soft"].waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["MIDI / Saída"].exists)
        XCTAssertFalse(app.buttons["Glide"].exists)
        XCTAssertFalse(app.staticTexts["Limite Velocity"].exists)
        capture("velocity-graph")
    }
    func testSettingsSourceAndKnob() throws {
        let app = start()
        app.buttons["Settings"].firstMatch.tap()
        let user = app.buttons["User"].firstMatch
        XCTAssertTrue(user.waitForExistence(timeout: 5))
        user.tap(); Thread.sleep(forTimeInterval: 1)
        let attack = app.buttons["Attack"].firstMatch
        XCTAssertTrue(attack.exists)
        let before = attack.value as? String
        attack.tap()
        let slider = app.otherElements["bronze.knob.slider"]
        XCTAssertTrue(slider.waitForExistence(timeout: 3))
        XCTAssertEqual(attack.value as? String, before, "Opening a knob must not change its value")
        app.buttons["Aumentar Attack"].tap()
        let edited = attack.value as? String
        XCTAssertNotEqual(before, edited)
        let closed = XCTNSPredicateExpectation(predicate: NSPredicate(format: "exists == false"), object: slider)
        XCTAssertEqual(XCTWaiter.wait(for: [closed], timeout: 4), .completed)
        app.buttons["Default"].tap(); Thread.sleep(forTimeInterval: 1)
        XCTAssertEqual(attack.value as? String, "0 ms")
        user.tap(); Thread.sleep(forTimeInterval: 1)
        XCTAssertEqual(attack.value as? String, edited)
        capture("user-parameters-restored")
    }
    func testBackgroundKeepsPad() throws {
        let app = start()
        app.buttons["bronze.pads.toggle"].tap()
        let pad = app.buttons["bronze.pad.0"]
        XCTAssertTrue(pad.waitForExistence(timeout: 10))
        if pad.value as? String != "Tocando" { pad.tap() }
        XCTAssertEqual(pad.value as? String, "Tocando")
        XCUIDevice.shared.press(.home)
        Thread.sleep(forTimeInterval: 3)
        app.activate()
        XCTAssertTrue(pad.waitForExistence(timeout: 5))
        XCTAssertEqual(pad.value as? String, "Tocando")
        pad.tap()
        XCTAssertEqual(pad.value as? String, "Parado")
    }
    func testBankModesAndClipboard() throws {
        let app = start()
        let bankA = app.buttons["bronze.bank.0"]
        let bankB = app.buttons["bronze.bank.1"]
        bankA.tap()
        let origin = app.buttons["bronze.preset.0"]
        origin.tap()
        origin.press(forDuration: 0.8)
        let name = app.textFields["Nome do preset"]
        XCTAssertTrue(name.waitForExistence(timeout: 5))
        name.tap()
        name.typeKey("a", modifierFlags: .command)
        name.typeText("Som QA")
        app.buttons["OK"].tap()

        bankA.press(forDuration: 0.8)
        app.buttons["Advanced"].tap()
        for mode in ["Default", "Bank", "Master"] {
            let button = app.buttons[mode]
            button.tap()
            XCTAssertTrue(button.isSelected, mode)
        }
        app.buttons["Copiar banco"].tap()
        bankB.press(forDuration: 0.8)
        app.buttons["Colar banco"].tap()
        app.alerts.buttons["Colar banco"].tap()
        bankB.tap()
        XCTAssertTrue(app.buttons["bronze.preset.16"].label.contains("Som QA"))
        bankB.press(forDuration: 0.8)
        app.buttons["Advanced"].tap()
        XCTAssertTrue(app.buttons["Master"].isSelected)
        app.buttons["Voltar"].tap()

        app.buttons["bronze.preset.16"].tap()
        let copy = app.buttons["Copy"]
        XCTAssertTrue(copy.waitForExistence(timeout: 3))
        copy.tap()
        app.buttons["bronze.bank.2"].tap()
        let destination = app.buttons["bronze.preset.34"]
        destination.tap()
        app.buttons["Paste"].tap()
        if app.alerts.buttons["Colar"].waitForExistence(timeout: 1) { app.alerts.buttons["Colar"].tap() }
        let pasted = NSPredicate(format: "label CONTAINS %@", "Som QA")
        expectation(for: pasted, evaluatedWith: destination)
        waitForExpectations(timeout: 8)
        app.terminate()
        app.launch()
        app.buttons["bronze.bank.2"].tap()
        XCTAssertTrue(app.buttons["bronze.preset.34"].label.contains("Som QA"))
    }

    func testPresetAndEffectsEditing() throws {
        let app = start()
        let toggle = app.buttons["bronze.keyboard.toggle"]
        if toggle.label == "Keyboard" { toggle.tap() }
        let second = app.buttons.matching(NSPredicate(format: "label BEGINSWITH %@", "Preset 2:")).firstMatch
        XCTAssertTrue(second.waitForExistence(timeout: 5))
        second.tap(); Thread.sleep(forTimeInterval: 1)
        second.press(forDuration: 0.8)
        XCTAssertTrue(app.buttons["Salvar nome e cor"].waitForExistence(timeout: 5))
        capture("preset-editor")
        app.buttons["Voltar"].tap()
        app.buttons["bronze.pads.toggle"].tap()
        XCTAssertTrue(app.buttons["Bump"].firstMatch.waitForExistence(timeout: 5))
        app.buttons["Church"].press(forDuration: 0.8)
        XCTAssertGreaterThan(app.staticTexts.matching(identifier: "EDIT").count, 0)
        capture("church-edit")
        app.buttons["Bump"].firstMatch.tap()
        XCTAssertTrue(app.textFields["Nome"].waitForExistence(timeout: 5))
        XCTAssertEqual(app.textFields["Nome"].value as? String, "Bump")
        capture("bump-editor")
    }
}
