import UIKit
import ObjectiveC

/// Teclado próprio do Bronze Keys no iPad e no iPhone: aparência do teclado
/// escuro do iPhone, só letras e números, sem barra de sugestões. Os teclados
/// do sistema ocupam metade da tela e empurravam a interface.
/// No Mac continua o teclado físico.
enum BronzeKeyboard {
    static func install() {
        #if !targetEnvironment(macCatalyst)
        guard !ProcessInfo.processInfo.isiOSAppOnMac else { return }
        swizzleBecomeFirstResponder(UITextField.self, #selector(UITextField.bronzeKeyboard_becomeFirstResponder))
        swizzleBecomeFirstResponder(UITextView.self, #selector(UITextView.bronzeKeyboard_becomeFirstResponder))
        #endif
    }

    private static func swizzleBecomeFirstResponder(_ type: AnyClass, _ replacement: Selector) {
        let original = #selector(UIResponder.becomeFirstResponder)
        guard let originalMethod = class_getInstanceMethod(type, original),
              let replacementMethod = class_getInstanceMethod(type, replacement) else { return }
        // A classe herda o método do UIResponder: primeiro ela ganha a própria
        // cópia, depois troca, para não mexer nos outros responders.
        if class_addMethod(type, original, method_getImplementation(replacementMethod), method_getTypeEncoding(replacementMethod)) {
            class_replaceMethod(type, replacement, method_getImplementation(originalMethod), method_getTypeEncoding(originalMethod))
        } else {
            method_exchangeImplementations(originalMethod, replacementMethod)
        }
    }

    /// E-mail e senha (login) precisam de @ e ponto: ficam com o teclado do sistema.
    /// A tela de desbloquear a biblioteca usa sempre o do sistema, no iPhone e no iPad (pedido); o CPF é o único
    /// campo com numbersAndPunctuation.
    @MainActor static func wants(_ traits: UITextInputTraits) -> Bool {
        if BronzePortraitRequest.active { return false }
        if traits.isSecureTextEntry == true { return false }
        if let type = traits.keyboardType, type == .emailAddress || type == .URL || type == .numbersAndPunctuation { return false }
        if let content = traits.textContentType ?? nil,
           [.emailAddress, .username, .password, .newPassword, .URL].contains(content) { return false }
        return true
    }

    static func prepare(_ input: UIResponder & UITextInput) {
        if let field = input as? UITextField {
            field.autocorrectionType = .no
            field.spellCheckingType = .no
            field.smartQuotesType = .no
            field.smartDashesType = .no
        } else if let view = input as? UITextView {
            view.autocorrectionType = .no
            view.spellCheckingType = .no
            view.smartQuotesType = .no
            view.smartDashesType = .no
        }
        input.inputAssistantItem.leadingBarButtonGroups = []
        input.inputAssistantItem.trailingBarButtonGroups = []
    }
}

extension UITextField {
    @objc func bronzeKeyboard_becomeFirstResponder() -> Bool {
        if inputView == nil || inputView is BronzeKeyboardView {
            if BronzeKeyboard.wants(self) {
                BronzeKeyboard.prepare(self)
                inputView = BronzeKeyboardView(target: self)
            } else {
                inputView = nil
            }
        }
        return bronzeKeyboard_becomeFirstResponder()
    }
}

extension UITextView {
    @objc func bronzeKeyboard_becomeFirstResponder() -> Bool {
        if isEditable, inputView == nil || inputView is BronzeKeyboardView {
            if BronzeKeyboard.wants(self) {
                BronzeKeyboard.prepare(self)
                inputView = BronzeKeyboardView(target: self)
            } else {
                inputView = nil
            }
        }
        return bronzeKeyboard_becomeFirstResponder()
    }
}

/// Sem som nas teclas (pedido dele): não toca o clique do sistema.
final class BronzeKeyboardView: UIInputView {
    private enum Key: Equatable { case character(String), shift, delete, space, done, blank(CGFloat) }

    private weak var target: (UIResponder & UITextInput)?
    private var shifted = false
    /// Dois toques no Shift travam a maiúscula até tocar nele de novo, como no teclado do iPhone.
    private var capsLocked = false
    private var lastShiftTap: TimeInterval = 0
    private var deleteTimer: Timer?
    private var letterButtons: [(UIButton, String)] = []
    private weak var shiftButton: UIButton?
    private let rows: [[Key]] = [
        "1234567890".map { .character(String($0)) },
        "qwertyuiop".map { .character(String($0)) },
        [.blank(0.5)] + "asdfghjkl".map { .character(String($0)) } + [.blank(0.5)],
        [.shift] + "zxcvbnm".map { .character(String($0)) } + [.delete],
        [.blank(2.5), .space, .done],
    ]

    private static var phone: Bool { UIDevice.current.userInterfaceIdiom == .phone }
    private static var keyHeight: CGFloat { phone ? 32 : 46 }
    private static var gap: CGFloat { phone ? 5 : 7 }
    private static var height: CGFloat { keyHeight * 5 + gap * 6 }

    // Cores do teclado escuro do iPhone.
    private static let letterColor = UIColor(red: 0.42, green: 0.42, blue: 0.42, alpha: 1)
    private static let letterPressed = UIColor(red: 0.27, green: 0.27, blue: 0.27, alpha: 1)
    private static let specialColor = UIColor(red: 0.27, green: 0.27, blue: 0.27, alpha: 1)
    private static let specialPressed = UIColor(red: 0.42, green: 0.42, blue: 0.42, alpha: 1)

    init(target: UIResponder & UITextInput) {
        self.target = target
        super.init(frame: CGRect(x: 0, y: 0, width: 320, height: Self.height), inputViewStyle: .keyboard)
        overrideUserInterfaceStyle = .dark
        allowsSelfSizing = true
        translatesAutoresizingMaskIntoConstraints = false
        buildRows()
    }

    required init?(coder: NSCoder) { nil }

    override var intrinsicContentSize: CGSize { CGSize(width: UIView.noIntrinsicMetric, height: Self.height) }

    private func buildRows() {
        let stack = UIStackView()
        stack.axis = .vertical
        stack.spacing = Self.gap
        stack.distribution = .fillEqually
        stack.translatesAutoresizingMaskIntoConstraints = false
        addSubview(stack)
        let side: CGFloat = Self.phone ? 4 : 8
        NSLayoutConstraint.activate([
            stack.topAnchor.constraint(equalTo: topAnchor, constant: Self.gap),
            stack.bottomAnchor.constraint(equalTo: safeAreaLayoutGuide.bottomAnchor, constant: -Self.gap),
            stack.centerXAnchor.constraint(equalTo: centerXAnchor),
            stack.leadingAnchor.constraint(greaterThanOrEqualTo: safeAreaLayoutGuide.leadingAnchor, constant: side),
            stack.widthAnchor.constraint(lessThanOrEqualToConstant: 980),
            {
                let full = stack.leadingAnchor.constraint(equalTo: safeAreaLayoutGuide.leadingAnchor, constant: side)
                full.priority = .defaultHigh
                return full
            }(),
        ])
        // Como no teclado do iPhone: toda linha mede 10 teclas. ASDF com meio recuo,
        // Shift/Apagar com 1,5 ao lado do ZXCVBNM, e o espaço no meio da última linha.
        var unit: UIView?
        for row in rows {
            let line = UIStackView()
            line.axis = .horizontal
            line.spacing = Self.gap
            stack.addArrangedSubview(line)
            for key in row {
                let view: UIView
                let units: CGFloat
                switch key {
                case .blank(let width): view = UIView(); units = width
                case .shift, .delete: view = makeButton(key); units = 1.5
                case .space: view = makeButton(key); units = 5
                case .done: view = makeButton(key); units = 2.5
                case .character: view = makeButton(key); units = 1
                }
                line.addArrangedSubview(view)
                if let unit {
                    let width = view.widthAnchor.constraint(equalTo: unit.widthAnchor, multiplier: units, constant: (units - 1) * Self.gap)
                    width.priority = UILayoutPriority(999)
                    width.isActive = true
                } else {
                    unit = view
                }
            }
        }
    }

    private func makeButton(_ key: Key) -> UIButton {
        let button = UIButton(type: .custom)
        let special: Bool
        switch key {
        case .character(let text):
            special = false
            button.setTitle(text, for: .normal)
            if text.first?.isLetter == true { letterButtons.append((button, text)) }
        case .shift:
            special = true
            button.setImage(UIImage(systemName: "shift"), for: .normal)
            shiftButton = button
        case .delete:
            special = true
            button.setImage(UIImage(systemName: "delete.left"), for: .normal)
        case .space:
            special = false
            button.setTitle("espaço", for: .normal)
        case .done:
            special = true
            button.setTitle("OK", for: .normal)
        case .blank:
            special = false
        }
        button.titleLabel?.font = .systemFont(ofSize: key == .space || key == .done ? (Self.phone ? 15 : 18) : (Self.phone ? 20 : 24))
        button.setTitleColor(.white, for: .normal)
        button.tintColor = .white
        button.backgroundColor = special ? Self.specialColor : Self.letterColor
        button.layer.cornerRadius = Self.phone ? 5 : 7
        button.layer.shadowColor = UIColor.black.cgColor
        button.layer.shadowOpacity = 0.35
        button.layer.shadowOffset = CGSize(width: 0, height: 1)
        button.layer.shadowRadius = 0
        button.accessibilityLabel = { () -> String? in
            switch key {
            case .character(let text): return text
            case .shift: return "Maiúscula"
            case .delete: return "Apagar"
            case .space: return "Espaço"
            case .done: return "OK"
            case .blank: return nil
            }
        }()
        let normal = special ? Self.specialColor : Self.letterColor
        let pressed = special ? Self.specialPressed : Self.letterPressed
        button.addAction(UIAction { [weak button] _ in button?.backgroundColor = pressed }, for: [.touchDown, .touchDragEnter])
        button.addAction(UIAction { [weak self, weak button] _ in
            button?.backgroundColor = normal
            if key == .shift, let self { button?.backgroundColor = self.shifted ? .white : normal }
            self?.stopDeleteRepeat()
        }, for: [.touchUpInside, .touchUpOutside, .touchCancel, .touchDragExit])
        button.addAction(UIAction { [weak self] _ in self?.press(key) }, for: .touchUpInside)
        if key == .delete {
            button.addAction(UIAction { [weak self] _ in self?.startDeleteRepeat() }, for: .touchDown)
        }
        return button
    }

    private func press(_ key: Key) {
        guard let target else { return }
        switch key {
        case .character(let text):
            target.insertText(shifted ? text.uppercased() : text)
            if shifted, !capsLocked { setShift(false) }
        case .space:
            target.insertText(" ")
        case .shift:
            let now = ProcessInfo.processInfo.systemUptime
            if capsLocked { setShift(false); lastShiftTap = 0 }
            else if now - lastShiftTap < 0.4 { setShift(true, locked: true); lastShiftTap = 0 }
            else { setShift(!shifted); lastShiftTap = now }
        case .blank:
            break
        case .delete:
            break // Apaga no toque (touchDown) e repete enquanto segura.
        case .done:
            if let field = target as? UITextField {
                if field.delegate?.textFieldShouldReturn?(field) ?? true {
                    // O mesmo caminho da tecla Return: dispara o onSubmit do SwiftUI.
                    field.sendActions(for: .editingDidEndOnExit)
                    field.resignFirstResponder()
                }
            } else {
                target.resignFirstResponder()
            }
        }
    }

    private func setShift(_ on: Bool, locked: Bool = false) {
        shifted = on
        capsLocked = locked
        for (button, text) in letterButtons { button.setTitle(on ? text.uppercased() : text, for: .normal) }
        shiftButton?.backgroundColor = on ? .white : Self.specialColor
        shiftButton?.tintColor = on ? .black : .white
        shiftButton?.setImage(UIImage(systemName: locked ? "capslock.fill" : on ? "shift.fill" : "shift"), for: .normal)
        shiftButton?.accessibilityValue = locked ? "Travada" : on ? "Ligada" : "Desligada"
    }

    private func startDeleteRepeat() {
        target?.deleteBackward()
        deleteTimer?.invalidate()
        deleteTimer = Timer.scheduledTimer(withTimeInterval: 0.45, repeats: false) { [weak self] _ in
            self?.deleteTimer = Timer.scheduledTimer(withTimeInterval: 0.08, repeats: true) { [weak self] _ in
                self?.target?.deleteBackward()
            }
        }
    }

    private func stopDeleteRepeat() {
        deleteTimer?.invalidate()
        deleteTimer = nil
    }
}
