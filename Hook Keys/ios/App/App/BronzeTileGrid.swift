import SwiftUI
import UIKit

struct BronzeTile: Equatable, Identifiable {
    let id: String
    let title: String
    let color: UInt32
    var identifier = ""
    var status: String?
    var statusColor: UInt32 = 0xffffffff // RGBA
    // Status como etiqueta escura (selo dos favoritos: Premium, Pro, Lite, Especiales).
    var statusBadge = false
    var progress: Double?
    var current = false
    var highlighted = false
    var enabled = true
}

struct BronzeTileSection: Equatable, Identifiable {
    let id: String
    let name: String?
    let tiles: [BronzeTile]
}

/// Grade de timbres da biblioteca. O Pro tem mais de 400 timbres: a grade nativa monta só os
/// que estão na tela e os reaproveita, então a rolagem não pesa nem nos iPads antigos.
struct BronzeTileGrid: UIViewRepresentable {
    let sections: [BronzeTileSection]
    var initial: String?
    /// Timbres por linha: 4, ou 3 quando a coluna de categorias ocupa o lugar de uma.
    var columns = 4
    let tap: (String) -> Void
    let hold: (String) -> Void
    @Environment(\.isEnabled) private var enabled

    static func compact(_ height: CGFloat) -> Bool { height < 300 }

    func makeCoordinator() -> Coordinator { Coordinator(self) }

    func makeUIView(context: Context) -> UICollectionView {
        let coordinator = context.coordinator
        let columns = max(1, self.columns)
        let layout = UICollectionViewCompositionalLayout { [weak coordinator] index, environment in
            let compact = Self.compact(environment.container.contentSize.height)
            let item = NSCollectionLayoutItem(layoutSize: .init(widthDimension: .fractionalWidth(1 / CGFloat(columns)), heightDimension: .fractionalHeight(1)))
            let group = NSCollectionLayoutGroup.horizontal(
                layoutSize: .init(widthDimension: .fractionalWidth(1), heightDimension: .absolute(compact ? 40 : 46)), subitem: item, count: columns)
            group.interItemSpacing = .fixed(6)
            let section = NSCollectionLayoutSection(group: group)
            section.interGroupSpacing = 6
            section.contentInsets = .init(top: 0, leading: 0, bottom: 6, trailing: 0)
            if let sections = coordinator?.parent.sections, sections.indices.contains(index), sections[index].name != nil {
                section.contentInsets.top = 6
                let header = NSCollectionLayoutBoundarySupplementaryItem(
                    layoutSize: .init(widthDimension: .fractionalWidth(1), heightDimension: .absolute(compact ? 22 : 28)),
                    elementKind: UICollectionView.elementKindSectionHeader, alignment: .top)
                section.boundarySupplementaryItems = [header]
            }
            return section
        }
        let view = UICollectionView(frame: .zero, collectionViewLayout: layout)
        view.backgroundColor = .clear
        view.alwaysBounceVertical = true
        view.register(BronzeTileCell.self, forCellWithReuseIdentifier: "tile")
        view.register(BronzeBandView.self, forSupplementaryViewOfKind: UICollectionView.elementKindSectionHeader, withReuseIdentifier: "band")
        view.dataSource = coordinator
        view.delegate = coordinator
        if BronzeTapHoldSurface.usesSecondaryClick {
            view.addInteraction(UIContextMenuInteraction(delegate: coordinator))
        } else {
            let long = UILongPressGestureRecognizer(target: coordinator, action: #selector(Coordinator.hold(_:)))
            long.minimumPressDuration = 0.56
            view.addGestureRecognizer(long)
        }
        return view
    }

    func updateUIView(_ view: UICollectionView, context: Context) {
        let coordinator = context.coordinator
        let previous = coordinator.parent.sections
        coordinator.parent = self
        view.isUserInteractionEnabled = enabled
        if coordinator.needsInitialScroll {
            coordinator.needsInitialScroll = false
            if let initial { DispatchQueue.main.async { [weak view] in if let view { coordinator.reveal(initial, in: view) } } }
        }
        guard previous != sections else { return }
        let sameLayout = previous.count == sections.count && zip(previous, sections).allSatisfy {
            $0.id == $1.id && $0.name == $1.name && $0.tiles.count == $1.tiles.count
        }
        guard sameLayout else { view.reloadData(); view.collectionViewLayout.invalidateLayout(); return }
        // Só o texto ou o estado mudou: atualiza as células visíveis sem refazer a lista.
        for path in view.indexPathsForVisibleItems {
            (view.cellForItem(at: path) as? BronzeTileCell)?.show(sections[path.section].tiles[path.item])
        }
    }

    final class Coordinator: NSObject, UICollectionViewDataSource, UICollectionViewDelegate, UIContextMenuInteractionDelegate {
        var parent: BronzeTileGrid
        var needsInitialScroll = true
        init(_ parent: BronzeTileGrid) { self.parent = parent }

        func numberOfSections(in view: UICollectionView) -> Int { parent.sections.count }
        func collectionView(_ view: UICollectionView, numberOfItemsInSection section: Int) -> Int { parent.sections[section].tiles.count }
        func collectionView(_ view: UICollectionView, cellForItemAt path: IndexPath) -> UICollectionViewCell {
            let cell = view.dequeueReusableCell(withReuseIdentifier: "tile", for: path)
            (cell as? BronzeTileCell)?.show(parent.sections[path.section].tiles[path.item])
            return cell
        }
        func collectionView(_ view: UICollectionView, viewForSupplementaryElementOfKind kind: String, at path: IndexPath) -> UICollectionReusableView {
            let band = view.dequeueReusableSupplementaryView(ofKind: kind, withReuseIdentifier: "band", for: path)
            (band as? BronzeBandView)?.show(parent.sections[path.section].name ?? "", compact: BronzeTileGrid.compact(view.bounds.height))
            return band
        }
        func collectionView(_ view: UICollectionView, didSelectItemAt path: IndexPath) {
            view.deselectItem(at: path, animated: false)
            if let tile = tile(at: path) { parent.tap(tile.id) }
        }
        private func tile(at path: IndexPath?) -> BronzeTile? {
            guard let path, parent.sections.indices.contains(path.section),
                  parent.sections[path.section].tiles.indices.contains(path.item) else { return nil }
            let tile = parent.sections[path.section].tiles[path.item]
            return tile.enabled ? tile : nil
        }
        @objc func hold(_ gesture: UILongPressGestureRecognizer) {
            guard gesture.state == .began, let view = gesture.view as? UICollectionView,
                  let tile = tile(at: view.indexPathForItem(at: gesture.location(in: view))) else { return }
            parent.hold(tile.id)
        }
        func contextMenuInteraction(_ interaction: UIContextMenuInteraction, configurationForMenuAtLocation location: CGPoint) -> UIContextMenuConfiguration? {
            guard let view = interaction.view as? UICollectionView, let tile = tile(at: view.indexPathForItem(at: location)) else { return nil }
            DispatchQueue.main.async { [weak self] in self?.parent.hold(tile.id) }
            return nil
        }
        func reveal(_ id: String, in view: UICollectionView) {
            for (section, value) in parent.sections.enumerated() {
                guard let item = value.tiles.firstIndex(where: { $0.id == id }) else { continue }
                view.layoutIfNeeded()
                guard view.bounds.height > 0, view.numberOfSections > section, view.numberOfItems(inSection: section) > item else { return }
                view.scrollToItem(at: IndexPath(item: item, section: section), at: .centeredVertically, animated: false)
                return
            }
        }
    }
}

/// Nome da categoria numa etiqueta retangular (cantos levemente arredondados) no meio, com linha pontilhada para a esquerda e para a direita.
/// Rola junto com os timbres: prender no topo refaz o layout a cada quadro e dobra o custo da rolagem.
private final class BronzeBandView: UICollectionReusableView {
    static let orange = UIColor(red: 0xf5 / 255, green: 0x82 / 255, blue: 0x1f / 255, alpha: 1)
    private let chip = CAShapeLayer()
    private let label = UILabel()
    private let dots = CAShapeLayer()
    override init(frame: CGRect) {
        super.init(frame: frame)
        // Nome da categoria em etiqueta branca com letra preta; só os pontilhados ficam laranja.
        chip.fillColor = UIColor.white.cgColor
        label.textColor = .black
        label.isAccessibilityElement = true
        label.accessibilityTraits = .header
        dots.strokeColor = Self.orange.cgColor
        dots.lineWidth = 2
        dots.lineCap = .round
        dots.lineDashPattern = [0.1, 5]
        layer.addSublayer(dots)
        layer.addSublayer(chip)
        addSubview(label)
    }
    required init?(coder: NSCoder) { nil }
    func show(_ name: String, compact: Bool) {
        label.text = name
        label.font = BronzeTileCell.font(compact ? 12 : 15)
        label.accessibilityIdentifier = "bronze.library.section.\(name)"
        setNeedsLayout()
    }
    override func layoutSubviews() {
        super.layoutSubviews()
        // Etiqueta retangular no meio, de cantos levemente arredondados; a linha pontilhada
        // sai das duas pontas dela, uma para a esquerda e outra para a direita.
        let h = bounds.height, radius = min(6, h / 2), padding: CGFloat = 12
        let textWidth = max(0, min(bounds.width * 0.6 - 2 * padding, label.sizeThatFits(bounds.size).width))
        let width = textWidth + 2 * padding
        let left = bounds.midX - width / 2, right = left + width
        label.frame = CGRect(x: left + padding, y: 0, width: textWidth, height: h)
        label.textAlignment = .center
        chip.frame = bounds
        chip.path = UIBezierPath(roundedRect: CGRect(x: left, y: 0, width: width, height: h), cornerRadius: radius).cgPath
        let path = UIBezierPath()
        if left - 8 > bounds.minX + 1 {
            path.move(to: CGPoint(x: bounds.minX + 1, y: bounds.midY))
            path.addLine(to: CGPoint(x: left - 8, y: bounds.midY))
        }
        if right + 8 < bounds.maxX - 1 {
            path.move(to: CGPoint(x: right + 8, y: bounds.midY))
            path.addLine(to: CGPoint(x: bounds.maxX - 1, y: bounds.midY))
        }
        dots.frame = bounds
        dots.path = path.cgPath
    }
}

private final class BronzeTileCell: UICollectionViewCell {
    private let background = UIImageView()
    private let title = UILabel()
    private let status = UILabel()
    private let bar = UIProgressView(progressViewStyle: .bar)
    private var border: CALayer?
    private var tile: BronzeTile?
    private var motion: (current: Bool, highlighted: Bool, size: CGSize) = (false, false, .zero)

    static func font(_ size: CGFloat) -> UIFont {
        UIFont(name: "JetBrainsMono-ExtraBold", size: size) ?? .boldSystemFont(ofSize: size)
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        // Visual dos presets: vidro escuro, LED da cor na lateral esquerda e o nome alinhado à esquerda.
        title.textAlignment = .left
        title.textColor = UIColor(white: 1, alpha: 0.9)
        title.numberOfLines = 2
        status.textAlignment = .left
        status.font = Self.font(9)
        bar.progressTintColor = .white
        bar.trackTintColor = UIColor(white: 0, alpha: 0.25)
        for view in [background, title, status, bar] { contentView.addSubview(view) }
        isAccessibilityElement = true
        accessibilityTraits = .button
    }
    required init?(coder: NSCoder) { nil }

    override var isHighlighted: Bool { didSet { contentView.alpha = isHighlighted ? 0.75 : 1 } }

    func show(_ next: BronzeTile) {
        guard next != tile else { return }
        tile = next
        title.text = next.title
        title.font = Self.font(next.status == nil ? 13 : 12)
        status.text = next.statusBadge ? next.status?.uppercased() : next.status
        status.isHidden = next.status == nil
        title.textColor = next.current ? .black : UIColor(white: 1, alpha: 0.9)
        status.textAlignment = next.statusBadge ? .center : .left
        status.backgroundColor = next.statusBadge
            ? (next.current ? UIColor(red: 10 / 255, green: 8 / 255, blue: 6 / 255, alpha: 0.72) : UIColor(white: 1, alpha: 0.09)) : .clear
        status.layer.cornerRadius = next.statusBadge ? 4 : 0
        status.layer.masksToBounds = next.statusBadge
        let rgba = next.statusColor
        status.textColor = UIColor(red: CGFloat(rgba >> 24 & 255) / 255, green: CGFloat(rgba >> 16 & 255) / 255,
                                   blue: CGFloat(rgba >> 8 & 255) / 255, alpha: CGFloat(rgba & 255) / 255)
        bar.isHidden = next.progress == nil
        bar.progress = Float(next.progress ?? 0)
        accessibilityLabel = [next.title, next.status].compactMap { $0 }.joined(separator: ", ")
        accessibilityIdentifier = next.identifier
        accessibilityTraits = next.enabled ? (next.current ? [.button, .selected] : .button) : [.button, .notEnabled]
        setNeedsLayout()
    }

    override func prepareForReuse() {
        super.prepareForReuse()
        contentView.alpha = 1
    }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        motion = (false, false, .zero)
        setNeedsLayout()
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        guard let tile, bounds.width > 0 else { return }
        background.frame = contentView.bounds
        background.image = Self.surface(tile.color, current: tile.current, size: bounds.size, scale: traitCollection.displayScale)
        // O timbre em uso brilha na própria cor em volta, como o preset ativo.
        layer.shadowColor = Self.color(tile.color).cgColor
        layer.shadowOpacity = tile.current ? 0.5 : 0
        layer.shadowRadius = 8
        layer.shadowOffset = .zero
        layer.shadowPath = tile.current ? UIBezierPath(roundedRect: bounds, cornerRadius: BronzeTheme.buttonCornerRadius).cgPath : nil
        let inner = CGRect(x: 14, y: 0, width: max(1, bounds.width - 20), height: bounds.height)
        if tile.status == nil { title.frame = inner }
        else {
            let height = min(title.sizeThatFits(CGSize(width: inner.width, height: .greatestFiniteMagnitude)).height, bounds.height - 14)
            let gap: CGFloat = tile.progress == nil ? 2 : 6
            let top = max(1, (bounds.height - height - gap - 12) / 2)
            title.frame = CGRect(x: inner.minX, y: top, width: inner.width, height: height)
            status.frame = CGRect(x: inner.minX, y: top + height + gap, width: inner.width, height: 12)
            if tile.statusBadge {
                let width = min(inner.width, status.sizeThatFits(CGSize(width: inner.width, height: 12)).width + 12)
                status.frame = CGRect(x: inner.minX, y: top + height + gap, width: width, height: 12)
            }
            bar.frame = CGRect(x: inner.minX, y: top + height + 1, width: inner.width - 3, height: 3)
        }
        decorate(tile)
    }

    /// Borda colorida do timbre em uso e brilho do que acabou de baixar: animações do sistema,
    /// sem redesenhar a lista a cada quadro.
    private func decorate(_ tile: BronzeTile) {
        guard motion != (tile.current, tile.highlighted, bounds.size) else { return }
        motion = (tile.current, tile.highlighted, bounds.size)
        border?.removeFromSuperlayer(); border = nil
        guard tile.current || tile.highlighted else { return }
        let still = UIAccessibility.isReduceMotionEnabled
        let shape = CAShapeLayer()
        let width: CGFloat = tile.current ? 3 : 2
        shape.path = UIBezierPath(roundedRect: bounds.insetBy(dx: width / 2, dy: width / 2), cornerRadius: BronzeTheme.buttonCornerRadius).cgPath
        shape.fillColor = nil
        shape.strokeColor = UIColor.white.cgColor
        shape.lineWidth = width
        let holder: CALayer
        if tile.current {
            holder = CALayer()
            let colors = CAGradientLayer()
            colors.type = .conic
            colors.colors = [UIColor.red, .yellow, .green, .cyan, .blue, .purple, .red].map(\.cgColor)
            colors.startPoint = CGPoint(x: 0.5, y: 0.5); colors.endPoint = CGPoint(x: 1, y: 0.5)
            let side = hypot(bounds.width, bounds.height)
            colors.frame = CGRect(x: bounds.midX - side / 2, y: bounds.midY - side / 2, width: side, height: side)
            holder.mask = shape
            holder.addSublayer(colors)
            if !still {
                let turn = CABasicAnimation(keyPath: "transform.rotation.z")
                turn.fromValue = 0; turn.toValue = Double.pi * 2; turn.duration = 3
                turn.repeatCount = .infinity; turn.isRemovedOnCompletion = false
                colors.add(turn, forKey: "turn")
            }
        } else {
            holder = shape
            if !still {
                let pulse = CABasicAnimation(keyPath: "opacity")
                pulse.fromValue = 0.3; pulse.toValue = 1; pulse.duration = 0.41; pulse.autoreverses = true
                pulse.repeatCount = .infinity; pulse.isRemovedOnCompletion = false
                shape.add(pulse, forKey: "pulse")
            }
        }
        holder.frame = bounds
        contentView.layer.addSublayer(holder)
        border = holder
    }

    static func color(_ hex: UInt32, alpha: CGFloat = 1) -> UIColor {
        UIColor(red: CGFloat(hex >> 16 & 255) / 255, green: CGFloat(hex >> 8 & 255) / 255, blue: CGFloat(hex & 255) / 255, alpha: alpha)
    }

    // O fundo é desenhado uma vez por cor, estado e tamanho e reaproveitado por todos os botões.
    // Apagado: vidro escuro com um toque da cor e o LED colorido na lateral. Em uso: a cor cheia com brilho.
    private static let surfaces = NSCache<NSString, UIImage>()
    private static func surface(_ hex: UInt32, current: Bool, size: CGSize, scale: CGFloat) -> UIImage {
        let key = "\(hex)-\(current)-\(Int(size.width * 2))x\(Int(size.height * 2))" as NSString
        if let image = surfaces.object(forKey: key) { return image }
        let base = color(hex)
        let format = UIGraphicsImageRendererFormat()
        format.scale = max(1, scale)
        let image = UIGraphicsImageRenderer(size: size, format: format).image { context in
            let cg = context.cgContext
            let bounds = CGRect(origin: .zero, size: size)
            let path = UIBezierPath(roundedRect: bounds.insetBy(dx: 0.5, dy: 0.5), cornerRadius: BronzeTheme.buttonCornerRadius)
            cg.saveGState()
            path.addClip()
            let space = CGColorSpaceCreateDeviceRGB()
            if current {
                base.setFill(); context.fill(bounds)
                if let shade = CGGradient(colorsSpace: space, colors: [UIColor(white: 1, alpha: 0.25), UIColor(white: 1, alpha: 0), UIColor(white: 0, alpha: 0.28)].map(\.cgColor) as CFArray,
                                          locations: [0, 0.5, 1]) {
                    cg.drawLinearGradient(shade, start: .zero, end: CGPoint(x: 0, y: size.height), options: [])
                }
            } else {
                Self.color(0x10131a).setFill(); context.fill(bounds)
                if let tint = CGGradient(colorsSpace: space, colors: [base.withAlphaComponent(0.16), UIColor(white: 1, alpha: 0.02)].map(\.cgColor) as CFArray,
                                         locations: [0, 1]) {
                    cg.drawLinearGradient(tint, start: .zero, end: CGPoint(x: size.width, y: size.height), options: [])
                }
            }
            // LED na lateral esquerda: na cor do timbre (branco quando está em uso).
            let led = UIBezierPath(roundedRect: CGRect(x: 5, y: 8, width: 3, height: max(4, size.height - 16)), cornerRadius: 1.5)
            cg.saveGState()
            if !current { cg.setShadow(offset: .zero, blur: 4, color: base.cgColor) }
            (current ? UIColor(white: 1, alpha: 0.85) : base).setFill()
            led.fill()
            cg.restoreGState()
            cg.restoreGState()
            (current ? base : base.withAlphaComponent(0.28)).setStroke()
            path.lineWidth = 1; path.stroke()
        }
        surfaces.setObject(image, forKey: key)
        return image
    }
}
